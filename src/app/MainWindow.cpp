#include "app/MainWindow.h"

#include "app/ThemeManager.h"
#include "app/TitleBar.h"
#include "app/TranslationManager.h"
#include "core/AppConfig.h"
#include "core/AppLog.h"
#include "core/DeviceManager.h"
#include "modules/dap/DapPage.h"
#include "modules/flash/FlashPage.h"
#include "modules/isd2360/Isd2360Page.h"
#include "modules/serial/SerialPanel.h"
#include "modules/settings/SettingsPage.h"
#include "modules/upgrade/UpgradePage.h"
#include "widgets/SvgIconHelper.h"

#if CHERRYLINK_HAS_QWINDOWKIT
#include <QWKWidgets/widgetwindowagent.h>
#endif

#include <QApplication>
#include <QButtonGroup>
#include <QClipboard>
#include <QCloseEvent>
#include <QEvent>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPushButton>
#include <QStackedWidget>
#include <QTimer>
#include <QVBoxLayout>

namespace CherryLink
{

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
{
    setMinimumSize(960, 640);
    resize(AppConfig::instance().windowSize());

    m_titleBar = new TitleBar(this);
    setupFramelessWindow();
    setupContentLayout();

    connect(m_titleBar, &TitleBar::minimizeRequested, this, &QWidget::showMinimized);
    connect(m_titleBar, &TitleBar::maximizeToggleRequested, this, [this]() {
        if (isMaximized())
        {
            showNormal();
        }
        else
        {
            showMaximized();
        }
    });
    connect(m_titleBar, &TitleBar::closeRequested, this, &QWidget::close);
    connect(m_titleBar, &TitleBar::themeToggleRequested, this, []() {
        ThemeManager::instance().toggleTheme();
    });
    connect(m_titleBar, &TitleBar::languageToggleRequested, this, []() {
        TranslationManager::instance().toggleLanguage();
    });
    connect(m_titleBar, &TitleBar::serialPopoutToggleRequested, this, []() {
        auto &cfg = AppConfig::instance();
        cfg.setSerialFloating(!cfg.serialFloating());
    });

    connect(&AppConfig::instance(),
            &AppConfig::serialFloatingChanged,
            this,
            &MainWindow::applySerialFloating);
    connect(&AppConfig::instance(),
            &AppConfig::isd2360EnabledChanged,
            this,
            [this](bool visible) { applyIsd2360Visible(visible, true); });
    connect(&ThemeManager::instance(), &ThemeManager::themeChanged, this, [this](ThemeMode mode) {
        refreshNavIcons();
        if (m_serialPopoutWindow)
        {
            m_serialPopoutWindow->setWindowIcon(SvgIconHelper::tintedIcon(
                QStringLiteral(":/icons/terminal.svg"),
                ThemeManager::instance().palette().accent,
                QSize(32, 32)));
        }
#if CHERRYLINK_HAS_QWINDOWKIT
        if (m_windowAgent)
        {
            m_windowAgent->setWindowAttribute(QStringLiteral("dark-mode"), mode == ThemeMode::Dark);
        }
#else
        Q_UNUSED(mode)
#endif
    });

    applySerialFloating(AppConfig::instance().serialFloating());
    applyIsd2360Visible(AppConfig::instance().isd2360Enabled());
    retranslateUi();
    refreshNavIcons();
    m_titleBar->setDeviceState(DeviceState::Disconnected, PinoutMode::Idle);

    auto &dm = DeviceManager::instance();
    connect(&dm, &DeviceManager::stateChanged, this, [this](DeviceState st, PinoutMode pm) {
        m_titleBar->setDeviceState(st, pm);
        if (st != DeviceState::Disconnected && m_permBanner)
        {
            m_permBanner->setVisible(false);
        }
    });
    connect(&dm,
            &DeviceManager::availableDevicesChanged,
            this,
            [this](const QVector<UsbDeviceInfo> &devices) {
                if (devices.isEmpty() && m_permBanner)
                {
                    m_permBanner->setVisible(false);
                }
            });
    connect(&dm, &DeviceManager::deviceIdentityChanged, this, [this](const DeviceIdentity &id) {
        m_titleBar->setDeviceTooltipInfo(id.serialNumber, id.productFwVersion);
    });
    connect(&dm, &DeviceManager::operationLockedChanged, this, &MainWindow::setModeSwitchLocked);
    connect(&dm,
            &DeviceManager::permissionErrorDetected,
            this,
            [this](bool isLinux, const QString &detail) {
                if (!m_permBanner)
                {
                    return;
                }
                if (isLinux)
                {
                    m_permBannerLabel->setText(
                        tr("USB permission denied (%1). Install udev rules to grant access:").arg(detail));
                    m_permCopyBtn->setVisible(true);
                }
                else
                {
                    m_permBannerLabel->setText(
                        tr("Cannot open WinUSB interface (%1). For legacy Bootloader boards, verify WinUSB driver binding via Zadig.").arg(detail));
                    m_permCopyBtn->setVisible(false);
                }
                m_permBanner->setVisible(true);
            });
    dm.start();

    if (AppConfig::instance().windowMaximized())
    {
        showMaximized();
    }

    AppLog::instance().info(QStringLiteral("App"),
                            QStringLiteral("CherryLinkDesktop Stage 3 hardware backend active."));
}

MainWindow::~MainWindow()
{
    if (m_dapPage)
    {
        m_dapPage->shutdownSidecar();
    }
    DeviceManager::instance().stop();
    if (m_serialPopoutWindow)
    {
        delete m_serialPopoutWindow;
        m_serialPopoutWindow = nullptr;
    }
}

void MainWindow::setupFramelessWindow()
{
#if CHERRYLINK_HAS_QWINDOWKIT
    m_windowAgent = new QWK::WidgetWindowAgent(this);
    m_windowAgent->setup(this);
    m_windowAgent->setTitleBar(m_titleBar);
    m_windowAgent->setSystemButton(QWK::WindowAgentBase::Minimize, m_titleBar->minimizeButton());
    m_windowAgent->setSystemButton(QWK::WindowAgentBase::Maximize, m_titleBar->maximizeButton());
    m_windowAgent->setSystemButton(QWK::WindowAgentBase::Close, m_titleBar->closeButton());
    for (QWidget *w : m_titleBar->interactiveWidgets())
    {
        m_windowAgent->setHitTestVisible(w, true);
    }
    m_windowAgent->setWindowAttribute(QStringLiteral("dark-mode"),
                                      ThemeManager::instance().currentTheme() == ThemeMode::Dark);
#else
    setWindowFlags(windowFlags() | Qt::FramelessWindowHint);
    m_titleBar->installEventFilter(this);
#endif
}

void MainWindow::setupContentLayout()
{
    auto *central = new QWidget(this);
    central->setObjectName(QStringLiteral("MainContainer"));
    setCentralWidget(central);

    auto *rootLayout = new QVBoxLayout(central);
    rootLayout->setContentsMargins(0, 0, 0, 0);
    rootLayout->setSpacing(0);
    rootLayout->addWidget(m_titleBar);

    m_permBanner = new QFrame(central);
    m_permBanner->setObjectName(QStringLiteral("NoticeBanner"));
    m_permBanner->setVisible(false);
    auto *permLayout = new QHBoxLayout(m_permBanner);
    permLayout->setContentsMargins(12, 6, 12, 6);
    permLayout->setSpacing(8);
    m_permBannerLabel = new QLabel(m_permBanner);
    m_permBannerLabel->setObjectName(QStringLiteral("NoticeBannerText"));
    m_permBannerLabel->setWordWrap(true);
    m_permCopyBtn = new QPushButton(m_permBanner);
    m_permDismissBtn = new QPushButton(m_permBanner);
    m_permDismissBtn->setProperty("variant", QStringLiteral("ghost"));
    permLayout->addWidget(m_permBannerLabel, 1);
    permLayout->addWidget(m_permCopyBtn);
    permLayout->addWidget(m_permDismissBtn);
    rootLayout->addWidget(m_permBanner);

    connect(m_permCopyBtn, &QPushButton::clicked, this, [this]() {
        if (auto *cb = QApplication::clipboard())
        {
            cb->setText(QStringLiteral(
                "sudo cp packaging/linux/99-cherrylink.rules /etc/udev/rules.d/ && "
                "sudo udevadm control --reload-rules && sudo udevadm trigger"));
            m_permCopyBtn->setText(tr("Copied"));
            QTimer::singleShot(1500, this, [this]() {
                m_permCopyBtn->setText(tr("Copy udev Command"));
            });
        }
    });
    connect(m_permDismissBtn, &QPushButton::clicked, this, [this]() {
        m_permBanner->setVisible(false);
    });

    auto *bodyContainer = new QWidget(central);
    auto *bodyLayout = new QHBoxLayout(bodyContainer);
    bodyLayout->setContentsMargins(0, 0, 0, 0);
    bodyLayout->setSpacing(0);

    // Left navigation bar
    m_sideNav = new QFrame(bodyContainer);
    m_sideNav->setObjectName(QStringLiteral("SideNav"));
    m_sideNav->setFixedWidth(182);

    auto *navLayout = new QVBoxLayout(m_sideNav);
    navLayout->setContentsMargins(10, 14, 10, 14);
    navLayout->setSpacing(6);

    m_navHeaderLabel = new QLabel(m_sideNav);
    m_navHeaderLabel->setObjectName(QStringLiteral("MutedLabel"));
    m_navHeaderLabel->setContentsMargins(8, 0, 8, 4);
    navLayout->addWidget(m_navHeaderLabel);

    m_navGroup = new QButtonGroup(this);
    m_navGroup->setExclusive(true);

    auto makeNavBtn = [&](int id) {
        auto *btn = new QPushButton(m_sideNav);
        btn->setProperty("navItem", true);
        btn->setCheckable(true);
        btn->setIconSize(QSize(18, 18));
        btn->setCursor(Qt::PointingHandCursor);
        navLayout->addWidget(btn);
        m_navGroup->addButton(btn, id);
        return btn;
    };

    m_navDapBtn = makeNavBtn(NavDap);
    m_navFlashBtn = makeNavBtn(NavFlash);
    m_navIsdBtn = makeNavBtn(NavIsd2360);
    m_navIsdBtn->setVisible(AppConfig::instance().isd2360Enabled());
    m_navSerialBtn = makeNavBtn(NavSerial);
    m_navUpgradeBtn = makeNavBtn(NavUpgrade);
    m_navSettingsBtn = makeNavBtn(NavSettings);
    m_navDapBtn->setChecked(true);

    navLayout->addStretch(1);

    m_lockNoticeLabel = new QLabel(m_sideNav);
    m_lockNoticeLabel->setObjectName(QStringLiteral("MutedLabel"));
    m_lockNoticeLabel->setWordWrap(true);
    m_lockNoticeLabel->setContentsMargins(8, 6, 8, 0);
    m_lockNoticeLabel->setVisible(false);
    navLayout->addWidget(m_lockNoticeLabel);

    bodyLayout->addWidget(m_sideNav);

    // Right 100% workspace stack
    m_pageStack = new QStackedWidget(bodyContainer);
    m_dapPage = new DapPage(m_pageStack);
    m_flashPage = new FlashPage(m_pageStack);

    // Serial standalone page container (hosts SerialPanel or detached notice card)
    m_serialPageContainer = new QWidget(m_pageStack);
    m_serialPageLayout = new QVBoxLayout(m_serialPageContainer);
    m_serialPageLayout->setContentsMargins(0, 0, 0, 0);
    m_serialPageLayout->setSpacing(0);

    m_serialPanel = new SerialPanel(m_serialPageContainer);
    m_serialPageLayout->addWidget(m_serialPanel, 1);

    m_serialDetachedCard = new QFrame(m_serialPageContainer);
    m_serialDetachedCard->setObjectName(QStringLiteral("CardPanel"));
    m_serialDetachedCard->setMaximumWidth(480);
    auto *detachedCardLayout = new QVBoxLayout(m_serialDetachedCard);
    detachedCardLayout->setContentsMargins(24, 24, 24, 24);
    detachedCardLayout->setSpacing(12);

    m_detachedTitleLabel = new QLabel(m_serialDetachedCard);
    m_detachedTitleLabel->setObjectName(QStringLiteral("PageTitle"));
    m_detachedTitleLabel->setAlignment(Qt::AlignCenter);

    m_detachedDescLabel = new QLabel(m_serialDetachedCard);
    m_detachedDescLabel->setObjectName(QStringLiteral("MutedLabel"));
    m_detachedDescLabel->setWordWrap(true);
    m_detachedDescLabel->setAlignment(Qt::AlignCenter);

    auto *detachedBtns = new QHBoxLayout();
    detachedBtns->setSpacing(10);
    m_focusSerialWinBtn = new QPushButton(m_serialDetachedCard);
    m_focusSerialWinBtn->setProperty("variant", QStringLiteral("primary"));
    m_dockSerialBackBtn = new QPushButton(m_serialDetachedCard);
    detachedBtns->addStretch(1);
    detachedBtns->addWidget(m_focusSerialWinBtn);
    detachedBtns->addWidget(m_dockSerialBackBtn);
    detachedBtns->addStretch(1);

    detachedCardLayout->addWidget(m_detachedTitleLabel);
    detachedCardLayout->addWidget(m_detachedDescLabel);
    detachedCardLayout->addLayout(detachedBtns);
    m_serialDetachedCard->setVisible(false);
    m_serialPageLayout->addWidget(m_serialDetachedCard, 0, Qt::AlignCenter);

    m_upgradePage = new UpgradePage(m_pageStack);
    m_settingsPage = new SettingsPage(m_pageStack);
    m_isdPage = new Isd2360Page(m_pageStack);

    m_pageStack->addWidget(m_dapPage);
    m_pageStack->addWidget(m_flashPage);
    m_pageStack->addWidget(m_serialPageContainer);
    m_pageStack->addWidget(m_upgradePage);
    m_pageStack->addWidget(m_settingsPage);
    m_pageStack->addWidget(m_isdPage);

    bodyLayout->addWidget(m_pageStack, 1);
    rootLayout->addWidget(bodyContainer, 1);

    connect(m_navGroup, &QButtonGroup::idClicked, this, [this](int id) {
        m_pageStack->setCurrentIndex(id);
        refreshNavIcons();
    });
    connect(m_serialPanel, &SerialPanel::popoutToggleRequested, this, []() {
        auto &cfg = AppConfig::instance();
        cfg.setSerialFloating(!cfg.serialFloating());
    });
    connect(m_focusSerialWinBtn, &QPushButton::clicked, this, [this]() {
        if (m_serialPopoutWindow)
        {
            m_serialPopoutWindow->show();
            m_serialPopoutWindow->raise();
            m_serialPopoutWindow->activateWindow();
        }
    });
    connect(m_dockSerialBackBtn, &QPushButton::clicked, this, []() {
        AppConfig::instance().setSerialFloating(false);
    });
}

void MainWindow::setModeSwitchLocked(bool locked)
{
    m_navDapBtn->setEnabled(!locked);
    m_navFlashBtn->setEnabled(!locked);
    // Keep Serial Console accessible during flashing / programming
    m_navUpgradeBtn->setEnabled(!locked);
    if (m_navIsdBtn)
    {
        m_navIsdBtn->setEnabled(!locked);
    }
    m_dapPage->setLocked(locked);
    m_flashPage->setLocked(locked);
    m_lockNoticeLabel->setVisible(locked);
}

void MainWindow::applyIsd2360Visible(bool visible, bool switchToPage)
{
    if (m_navIsdBtn)
    {
        m_navIsdBtn->setVisible(visible);
    }
    if (!visible && m_pageStack && m_pageStack->currentIndex() == NavIsd2360)
    {
        m_navFlashBtn->setChecked(true);
        m_pageStack->setCurrentIndex(NavFlash);
        refreshNavIcons();
    }
    else if (switchToPage && visible && m_navIsdBtn && m_navIsdBtn->isEnabled() && m_pageStack)
    {
        m_navIsdBtn->setChecked(true);
        m_pageStack->setCurrentIndex(NavIsd2360);
        refreshNavIcons();
    }
}

void MainWindow::ensurePopoutWindow()
{
    if (m_serialPopoutWindow)
    {
        return;
    }
    m_serialPopoutWindow = new QWidget(nullptr, Qt::Window);
    m_serialPopoutWindow->setObjectName(QStringLiteral("MainContainer"));
    m_serialPopoutWindow->setMinimumSize(660, 440);
    m_serialPopoutWindow->resize(AppConfig::instance().serialWindowSize());
    m_serialPopoutWindow->setWindowIcon(SvgIconHelper::tintedIcon(
        QStringLiteral(":/icons/terminal.svg"),
        ThemeManager::instance().palette().accent,
        QSize(32, 32)));

    m_serialPopoutLayout = new QVBoxLayout(m_serialPopoutWindow);
    m_serialPopoutLayout->setContentsMargins(0, 0, 0, 0);
    m_serialPopoutLayout->setSpacing(0);
    m_serialPopoutWindow->installEventFilter(this);
    m_serialPopoutWindow->setWindowTitle(tr("CherryLink - Serial Console"));
}

void MainWindow::applySerialFloating(bool floating)
{
    m_titleBar->setSerialFloating(floating);
    m_serialPanel->setFloating(floating);

    if (floating)
    {
        ensurePopoutWindow();
        m_serialPageLayout->removeWidget(m_serialPanel);
        m_serialDetachedCard->setVisible(true);
        m_serialPopoutLayout->addWidget(m_serialPanel);
        m_serialPanel->show();
        m_serialPopoutWindow->show();
        m_serialPopoutWindow->raise();
        m_serialPopoutWindow->activateWindow();
    }
    else
    {
        if (m_serialPopoutWindow)
        {
            if (m_serialPopoutWindow->isVisible())
            {
                AppConfig::instance().setSerialWindowSize(m_serialPopoutWindow->size());
            }
            m_serialPopoutLayout->removeWidget(m_serialPanel);
            m_serialPopoutWindow->hide();
        }
        m_serialDetachedCard->setVisible(false);
        m_serialPageLayout->insertWidget(0, m_serialPanel, 1);
        m_serialPanel->show();
    }
}

void MainWindow::changeEvent(QEvent *event)
{
    if (event)
    {
        if (event->type() == QEvent::WindowStateChange)
        {
            m_titleBar->setMaximizedState(isMaximized());
        }
        else if (event->type() == QEvent::LanguageChange)
        {
            retranslateUi();
        }
    }
    QMainWindow::changeEvent(event);
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    auto &cfg = AppConfig::instance();
    cfg.setWindowMaximized(isMaximized());
    if (!isMaximized())
    {
        cfg.setWindowSize(size());
    }
    if (m_serialPopoutWindow)
    {
        if (m_serialPopoutWindow->isVisible())
        {
            cfg.setSerialWindowSize(m_serialPopoutWindow->size());
        }
        m_serialPopoutWindow->removeEventFilter(this);
        m_serialPopoutWindow->close();
    }
    QMainWindow::closeEvent(event);
}

bool MainWindow::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_serialPopoutWindow && event)
    {
        if (event->type() == QEvent::Close)
        {
            event->ignore();
            AppConfig::instance().setSerialFloating(false);
            return true;
        }
    }
#if !CHERRYLINK_HAS_QWINDOWKIT
    if (watched == m_titleBar && event)
    {
        if (event->type() == QEvent::MouseButtonPress)
        {
            auto *me = static_cast<QMouseEvent *>(event);
            if (me->button() == Qt::LeftButton && !isMaximized())
            {
                m_fallbackDragActive = true;
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
                m_fallbackDragOffset = me->globalPosition().toPoint() - frameGeometry().topLeft();
#else
                m_fallbackDragOffset = me->globalPos() - frameGeometry().topLeft();
#endif
            }
        }
        else if (event->type() == QEvent::MouseMove && m_fallbackDragActive)
        {
            auto *me = static_cast<QMouseEvent *>(event);
            if (me->buttons() & Qt::LeftButton)
            {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
                move(me->globalPosition().toPoint() - m_fallbackDragOffset);
#else
                move(me->globalPos() - m_fallbackDragOffset);
#endif
            }
        }
        else if (event->type() == QEvent::MouseButtonRelease)
        {
            m_fallbackDragActive = false;
        }
        else if (event->type() == QEvent::MouseButtonDblClick)
        {
            if (isMaximized())
            {
                showNormal();
            }
            else
            {
                showMaximized();
            }
        }
    }
#endif
    return QMainWindow::eventFilter(watched, event);
}

void MainWindow::retranslateUi()
{
    setWindowTitle(QStringLiteral("CherryLink"));
    m_navHeaderLabel->setText(tr("Navigation"));
    m_navDapBtn->setText(tr("DAP Programmer"));
    m_navFlashBtn->setText(tr("Flash / EEPROM"));
    m_navSerialBtn->setText(tr("Serial Console"));
    m_navUpgradeBtn->setText(tr("Firmware Upgrade"));
    m_navSettingsBtn->setText(tr("Settings"));
    if (m_navIsdBtn)
    {
        m_navIsdBtn->setText(tr("ISD2360"));
    }
    m_lockNoticeLabel->setText(tr("Hardware Locked"));

    m_detachedTitleLabel->setText(tr("Serial Console is Open in a Separate Window"));
    m_detachedDescLabel->setText(
        tr("You can keep it side-by-side or on another monitor while using DAP or Flash tools."));
    m_focusSerialWinBtn->setText(tr("Focus Serial Window"));
    m_dockSerialBackBtn->setText(tr("Dock Back to Main Window"));
    m_permCopyBtn->setText(tr("Copy udev Command"));
    m_permDismissBtn->setText(tr("Dismiss"));

    if (m_serialPopoutWindow)
    {
        m_serialPopoutWindow->setWindowTitle(tr("CherryLink - Serial Console"));
    }
}

void MainWindow::refreshNavIcons()
{
    const ThemePalette &pal = ThemeManager::instance().palette();
    const int cur = m_pageStack ? m_pageStack->currentIndex() : NavDap;

    auto updateBtnIcon = [&](QPushButton *btn, const QString &path, int id) {
        const QColor color = (cur == id) ? pal.accent : pal.textSecondary;
        btn->setIcon(SvgIconHelper::tintedIcon(path, color, QSize(18, 18)));
    };

    updateBtnIcon(m_navDapBtn, QStringLiteral(":/icons/nav-dap.svg"), NavDap);
    updateBtnIcon(m_navFlashBtn, QStringLiteral(":/icons/nav-flash.svg"), NavFlash);
    updateBtnIcon(m_navSerialBtn, QStringLiteral(":/icons/terminal.svg"), NavSerial);
    updateBtnIcon(m_navUpgradeBtn, QStringLiteral(":/icons/nav-upgrade.svg"), NavUpgrade);
    updateBtnIcon(m_navSettingsBtn, QStringLiteral(":/icons/nav-settings.svg"), NavSettings);
    if (m_navIsdBtn)
    {
        updateBtnIcon(m_navIsdBtn, QStringLiteral(":/icons/nav-isd.svg"), NavIsd2360);
    }
}

} // namespace CherryLink
