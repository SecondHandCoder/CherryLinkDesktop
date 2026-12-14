#include "modules/settings/SettingsPage.h"

#include "app/ThemeManager.h"
#include "app/TranslationManager.h"
#include "core/AppConfig.h"
#include "modules/settings/Win7DriverInstaller.h"

#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QDesktopServices>
#include <QEvent>
#include <QFrame>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHideEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPushButton>
#include <QScrollArea>
#include <QSizePolicy>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

namespace CherryLink
{
namespace
{
constexpr const char *kUdevInstallCmd =
    "sudo cp packaging/linux/99-cherrylink.rules /etc/udev/rules.d/ && "
    "sudo udevadm control --reload-rules && sudo udevadm trigger";
} // namespace

SettingsPage::SettingsPage(QWidget *parent)
    : QWidget(parent)
{
    auto *outerLayout = new QVBoxLayout(this);
    outerLayout->setContentsMargins(0, 0, 0, 0);
    outerLayout->setSpacing(0);

    auto *scrollArea = new QScrollArea(this);
    scrollArea->setObjectName(QStringLiteral("SettingsScrollArea"));
    scrollArea->setWidgetResizable(true);
    scrollArea->setFrameShape(QFrame::NoFrame);
    scrollArea->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scrollArea->setStyleSheet(
        QStringLiteral("QScrollArea#SettingsScrollArea { background: transparent; border: none; }"));
    scrollArea->viewport()->setAutoFillBackground(false);

    auto *contentWidget = new QWidget(scrollArea);
    contentWidget->setObjectName(QStringLiteral("SettingsScrollContent"));
    contentWidget->setAutoFillBackground(false);
    contentWidget->setStyleSheet(
        QStringLiteral("QWidget#SettingsScrollContent { background: transparent; }"));

    auto *rootLayout = new QVBoxLayout(contentWidget);
    rootLayout->setContentsMargins(16, 16, 16, 16);
    rootLayout->setSpacing(12);

    m_titleLabel = new QLabel(contentWidget);
    m_titleLabel->setObjectName(QStringLiteral("PageTitle"));
    m_titleLabel->installEventFilter(this);

    m_titleTapTimer = new QTimer(this);
    m_titleTapTimer->setSingleShot(true);
    m_titleTapTimer->setInterval(2000);
    connect(m_titleTapTimer, &QTimer::timeout, this, [this]() {
        const int taps = m_titleTapCount;
        m_titleTapCount = 0;
        if (taps == 5)
        {
            const bool next = !AppConfig::instance().isd2360Enabled();
            AppConfig::instance().setIsd2360Enabled(next);
            QMessageBox::information(
                window(), tr("ISD2360 Tool"),
                next ? tr("Hidden ISD2360 Voice Studio unlocked.")
                     : tr("ISD2360 Voice Studio hidden."));
        }
    });
    m_subtitleLabel = new QLabel(contentWidget);
    m_subtitleLabel->setObjectName(QStringLiteral("PageSubtitle"));
    rootLayout->addWidget(m_titleLabel);
    rootLayout->addWidget(m_subtitleLabel);

    // 1. Appearance & Language
    m_uiGroup = new QGroupBox(contentWidget);
    auto *uiGrid = new QGridLayout(m_uiGroup);
    uiGrid->setHorizontalSpacing(14);
    uiGrid->setVerticalSpacing(10);

    m_themeLabel = new QLabel(m_uiGroup);
    m_themeCombo = new QComboBox(m_uiGroup);
    m_themeCombo->addItem(QString(), static_cast<int>(ThemeMode::Light));
    m_themeCombo->addItem(QString(), static_cast<int>(ThemeMode::Dark));

    m_langLabel = new QLabel(m_uiGroup);
    m_langCombo = new QComboBox(m_uiGroup);
    m_langCombo->addItem(QStringLiteral("简体中文"), static_cast<int>(Language::ZhCn));
    m_langCombo->addItem(QStringLiteral("English"), static_cast<int>(Language::EnUs));

    m_serialModeLabel = new QLabel(m_uiGroup);
    m_serialModeCombo = new QComboBox(m_uiGroup);
    m_serialModeCombo->addItem(QString(), static_cast<int>(SerialViewMode::EmbeddedPage));
    m_serialModeCombo->addItem(QString(), static_cast<int>(SerialViewMode::FloatingWindow));

    uiGrid->addWidget(m_themeLabel, 0, 0);
    uiGrid->addWidget(m_themeCombo, 0, 1);
    uiGrid->addWidget(m_langLabel, 1, 0);
    uiGrid->addWidget(m_langCombo, 1, 1);
    uiGrid->addWidget(m_serialModeLabel, 2, 0);
    uiGrid->addWidget(m_serialModeCombo, 2, 1);
    uiGrid->setColumnStretch(2, 1);
    rootLayout->addWidget(m_uiGroup);

    // 2. Network, Firmware & Desktop Update Repos
    m_netGroup = new QGroupBox(contentWidget);
    auto *netGrid = new QGridLayout(m_netGroup);
    netGrid->setHorizontalSpacing(14);
    netGrid->setVerticalSpacing(10);

    m_repoLabel = new QLabel(m_netGroup);
    m_repoEdit = new QLineEdit(m_netGroup);
    m_desktopRepoLabel = new QLabel(m_netGroup);
    m_desktopRepoEdit = new QLineEdit(m_netGroup);
    m_mirrorLabel = new QLabel(m_netGroup);
    m_mirrorEdit = new QLineEdit(m_netGroup);
    m_proxyLabel = new QLabel(m_netGroup);
    m_proxyEdit = new QLineEdit(m_netGroup);
    m_saveNetBtn = new QPushButton(m_netGroup);
    m_saveNetBtn->setProperty("variant", QStringLiteral("primary"));
    m_saveNetBtn->setMinimumHeight(32);
    m_saveNetBtn->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);

    netGrid->addWidget(m_repoLabel, 0, 0);
    netGrid->addWidget(m_repoEdit, 0, 1);
    netGrid->addWidget(m_desktopRepoLabel, 1, 0);
    netGrid->addWidget(m_desktopRepoEdit, 1, 1);
    netGrid->addWidget(m_mirrorLabel, 2, 0);
    netGrid->addWidget(m_mirrorEdit, 2, 1);
    netGrid->addWidget(m_proxyLabel, 3, 0);
    netGrid->addWidget(m_proxyEdit, 3, 1);
    netGrid->addWidget(m_saveNetBtn, 4, 1, Qt::AlignLeft);
    netGrid->setColumnStretch(1, 1);
    rootLayout->addWidget(m_netGroup);

    // 3. Windows 7 WinUSB & USB-CDC Driver Installer
    m_winDriverGroup = new QGroupBox(contentWidget);
    auto *winLayout = new QVBoxLayout(m_winDriverGroup);
    winLayout->setSpacing(8);

    m_winOsLabel = new QLabel(m_winDriverGroup);
    m_winOsLabel->setStyleSheet(QStringLiteral("font-weight: 600;"));
    m_winDriverDescLabel = new QLabel(m_winDriverGroup);
    m_winDriverDescLabel->setObjectName(QStringLiteral("MutedLabel"));
    m_winDriverDescLabel->setWordWrap(true);
    m_winDriverStatusLabel = new QLabel(m_winDriverGroup);
    m_winDriverStatusLabel->setObjectName(QStringLiteral("MutedLabel"));
    m_winDriverStatusLabel->setWordWrap(true);

    auto *winBtnRow = new QHBoxLayout();
    winBtnRow->setSpacing(8);
    m_installWinDriversBtn = new QPushButton(m_winDriverGroup);
    m_installWinDriversBtn->setMinimumHeight(32);
    m_installWinDriversBtn->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    if (Win7DriverInstaller::isWindows7())
    {
        m_installWinDriversBtn->setProperty("variant", QStringLiteral("primary"));
    }
    m_openWinDriversBtn = new QPushButton(m_winDriverGroup);
    m_openWinDriversBtn->setMinimumHeight(32);
    m_openWinDriversBtn->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    winBtnRow->addWidget(m_installWinDriversBtn);
    winBtnRow->addWidget(m_openWinDriversBtn);
    winBtnRow->addStretch(1);

    winLayout->addWidget(m_winOsLabel);
    winLayout->addWidget(m_winDriverDescLabel);
    winLayout->addLayout(winBtnRow);
    winLayout->addWidget(m_winDriverStatusLabel);
    rootLayout->addWidget(m_winDriverGroup);
#ifndef Q_OS_WIN
    m_winDriverGroup->setVisible(false);
#endif

    // 4. Linux udev permission helper
    m_linuxGroup = new QGroupBox(contentWidget);
    auto *linuxLayout = new QVBoxLayout(m_linuxGroup);
    linuxLayout->setSpacing(8);

    m_linuxDescLabel = new QLabel(m_linuxGroup);
    m_linuxDescLabel->setObjectName(QStringLiteral("MutedLabel"));
    m_linuxDescLabel->setWordWrap(true);
    linuxLayout->addWidget(m_linuxDescLabel);

    auto *cmdRow = new QHBoxLayout();
    cmdRow->setSpacing(8);
    m_udevCmdEdit = new QLineEdit(QString::fromLatin1(kUdevInstallCmd), m_linuxGroup);
    m_udevCmdEdit->setReadOnly(true);
    m_copyUdevBtn = new QPushButton(m_linuxGroup);
    m_copyUdevBtn->setMinimumHeight(32);
    m_copyUdevBtn->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    cmdRow->addWidget(m_udevCmdEdit, 1);
    cmdRow->addWidget(m_copyUdevBtn);
    linuxLayout->addLayout(cmdRow);
    rootLayout->addWidget(m_linuxGroup);

    rootLayout->addStretch(1);
    scrollArea->setWidget(contentWidget);
    outerLayout->addWidget(scrollArea);

    connect(m_themeCombo,
            QOverload<int>::of(&QComboBox::currentIndexChanged),
            this,
            [this](int idx) {
                if (idx >= 0)
                {
                    ThemeManager::instance().setTheme(
                        static_cast<ThemeMode>(m_themeCombo->itemData(idx).toInt()));
                }
            });

    connect(m_langCombo,
            QOverload<int>::of(&QComboBox::currentIndexChanged),
            this,
            [this](int idx) {
                if (idx >= 0)
                {
                    TranslationManager::instance().setLanguage(
                        static_cast<Language>(m_langCombo->itemData(idx).toInt()));
                }
            });

    connect(m_serialModeCombo,
            QOverload<int>::of(&QComboBox::currentIndexChanged),
            this,
            [this](int idx) {
                if (idx >= 0)
                {
                    const auto mode =
                        static_cast<SerialViewMode>(m_serialModeCombo->itemData(idx).toInt());
                    AppConfig::instance().setSerialFloating(
                        mode == SerialViewMode::FloatingWindow);
                }
            });

    connect(m_saveNetBtn, &QPushButton::clicked, this, [this]() {
        auto &cfg = AppConfig::instance();
        cfg.setGithubRepo(m_repoEdit->text());
        cfg.setDesktopGithubRepo(m_desktopRepoEdit->text());
        cfg.setGithubMirrorPrefix(m_mirrorEdit->text());
        cfg.setProxyUrl(m_proxyEdit->text());
    });

    connect(m_installWinDriversBtn, &QPushButton::clicked, this, [this]() {
        QString msg;
        if (Win7DriverInstaller::installDriversElevated(&msg))
        {
            m_winDriverStatusLabel->setText(msg);
        }
        else
        {
            m_winDriverStatusLabel->setText(msg);
            QMessageBox::warning(this, tr("Windows Driver Installer"), msg);
        }
    });

    connect(m_openWinDriversBtn, &QPushButton::clicked, this, [this]() {
        const QString drvDir = Win7DriverInstaller::driverDirectory();
        if (drvDir.isEmpty())
        {
            QMessageBox::information(
                this,
                tr("Windows Driver Installer"),
                tr("Bundled Win7 INF driver folder was not found."));
            return;
        }
        QDesktopServices::openUrl(QUrl::fromLocalFile(drvDir));
    });

    connect(m_copyUdevBtn, &QPushButton::clicked, this, [this]() {
        if (auto *cb = QApplication::clipboard())
        {
            cb->setText(m_udevCmdEdit->text());
            m_copyUdevBtn->setText(tr("Copied"));
            QTimer::singleShot(1500, this, [this]() {
                m_copyUdevBtn->setText(tr("Copy Command"));
            });
        }
    });

    connect(&ThemeManager::instance(), &ThemeManager::themeChanged, this, [this]() { syncFromConfig(); });
    connect(&TranslationManager::instance(),
            &TranslationManager::languageChanged,
            this,
            [this]() { syncFromConfig(); });
    connect(&AppConfig::instance(),
            &AppConfig::serialFloatingChanged,
            this,
            [this]() { syncFromConfig(); });

    retranslateUi();
    syncFromConfig();
}

void SettingsPage::changeEvent(QEvent *event)
{
    if (event && event->type() == QEvent::LanguageChange)
    {
        retranslateUi();
    }
    QWidget::changeEvent(event);
}

void SettingsPage::hideEvent(QHideEvent *event)
{
    if (m_titleTapTimer)
    {
        m_titleTapTimer->stop();
    }
    m_titleTapCount = 0;
    QWidget::hideEvent(event);
}

bool SettingsPage::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_titleLabel && event)
    {
        const QEvent::Type t = event->type();
        if (t == QEvent::MouseButtonPress || t == QEvent::MouseButtonDblClick)
        {
            auto *me = static_cast<QMouseEvent *>(event);
            if (me->button() == Qt::LeftButton)
            {
                return true;
            }
        }
        else if (t == QEvent::MouseButtonRelease)
        {
            auto *me = static_cast<QMouseEvent *>(event);
            if (me->button() == Qt::LeftButton && m_titleLabel->rect().contains(me->pos()))
            {
                if (!m_titleTapTimer->isActive())
                {
                    m_titleTapCount = 1;
                    m_titleTapTimer->start();
                }
                else
                {
                    ++m_titleTapCount;
                }
                return true;
            }
        }
    }
    return QWidget::eventFilter(watched, event);
}

void SettingsPage::retranslateUi()
{
    m_titleLabel->setText(tr("Application Settings"));
    m_subtitleLabel->setText(
        tr("Configure appearance, language, layout, GitHub update mirror/proxy and USB drivers"));

    m_uiGroup->setTitle(tr("Appearance & Language"));
    m_themeLabel->setText(tr("Theme:"));
    m_themeCombo->setItemText(0, tr("Light"));
    m_themeCombo->setItemText(1, tr("Dark"));
    m_langLabel->setText(tr("Language:"));
    m_serialModeLabel->setText(tr("Serial View Mode:"));
    m_serialModeCombo->setItemText(0, tr("Standalone Page"));
    m_serialModeCombo->setItemText(1, tr("Floating Window"));

    m_netGroup->setTitle(tr("Update Repositories & Network"));
    m_repoLabel->setText(tr("Firmware Repo:"));
    m_desktopRepoLabel->setText(tr("Desktop Repo:"));
    m_mirrorLabel->setText(tr("Mirror Prefix:"));
    m_mirrorEdit->setPlaceholderText(tr("Optional, e.g. https://ghproxy.net/"));
    m_proxyLabel->setText(tr("HTTP / SOCKS Proxy:"));
    m_proxyEdit->setPlaceholderText(
        tr("Optional, e.g. http://127.0.0.1:7890 or socks5://127.0.0.1:1080"));
    m_saveNetBtn->setText(tr("Save Network Settings"));

    m_winDriverGroup->setTitle(tr("Windows Driver Compatibility (WinUSB & USB-CDC)"));
    const QString osName = Win7DriverInstaller::osDisplayName();
    const bool isWin7 = Win7DriverInstaller::isWindows7();
    if (isWin7)
    {
        m_winOsLabel->setText(tr("Detected OS: %1 (Windows 7 driver installation required)").arg(osName));
        m_winDriverDescLabel->setText(
            tr("Windows 7 does not natively process MS OS 2.0 descriptors or bind usbser.sys automatically. "
               "Click below to elevate and install both WinUSB (CMSIS-DAP v2 / Bootloader) and USB-CDC serial INF drivers."));
        m_installWinDriversBtn->setText(tr("One-Click Install Win7 Drivers (Admin)"));
        m_installWinDriversBtn->setVisible(true);
        m_installWinDriversBtn->setEnabled(Win7DriverInstaller::hasBundledDrivers());
    }
    else
    {
        m_winOsLabel->setText(tr("Detected OS: %1 (Native MS OS 2.0 + USB-CDC supported)").arg(osName));
        m_winDriverDescLabel->setText(
            tr("Windows 10/11 natively binds WinUSB (MS OS 2.0 WCID) and usbser.sys automatically; do NOT install Windows 7 INF drivers on this OS."));
        m_installWinDriversBtn->setVisible(false);
        m_installWinDriversBtn->setEnabled(false);
    }
    m_openWinDriversBtn->setText(tr("Open Driver Folder"));
    if (m_winDriverStatusLabel->text().isEmpty())
    {
        m_winDriverStatusLabel->setText(
            Win7DriverInstaller::hasBundledDrivers()
                ? tr("Bundled drivers ready: %1").arg(Win7DriverInstaller::driverDirectory())
                : tr("Bundled driver folder not found."));
    }

    m_linuxGroup->setTitle(tr("Linux USB & Serial Permissions (No Kernel Driver Needed)"));
    m_linuxDescLabel->setText(
        tr("Linux needs NO extra kernel driver (usbfs and cdc_acm are built into the kernel). "
           "If non-root access fails with LIBUSB_ERROR_ACCESS or /dev/ttyACM* permission denied, install 99-cherrylink.rules:"));
    m_copyUdevBtn->setText(tr("Copy Command"));
}

void SettingsPage::syncFromConfig()
{
    const auto &cfg = AppConfig::instance();

    m_themeCombo->blockSignals(true);
    m_themeCombo->setCurrentIndex(
        m_themeCombo->findData(static_cast<int>(ThemeManager::instance().currentTheme())));
    m_themeCombo->blockSignals(false);

    m_langCombo->blockSignals(true);
    m_langCombo->setCurrentIndex(
        m_langCombo->findData(static_cast<int>(TranslationManager::instance().currentLanguage())));
    m_langCombo->blockSignals(false);

    m_serialModeCombo->blockSignals(true);
    m_serialModeCombo->setCurrentIndex(m_serialModeCombo->findData(
        static_cast<int>(cfg.serialFloating() ? SerialViewMode::FloatingWindow
                                              : SerialViewMode::EmbeddedPage)));
    m_serialModeCombo->blockSignals(false);

    m_repoEdit->setText(cfg.githubRepo());
    m_desktopRepoEdit->setText(cfg.desktopGithubRepo());
    m_mirrorEdit->setText(cfg.githubMirrorPrefix());
    m_proxyEdit->setText(cfg.proxyUrl());
}

} // namespace CherryLink
