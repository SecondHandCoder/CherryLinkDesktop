#include "app/TitleBar.h"

#include "app/ThemeManager.h"
#include "app/TranslationManager.h"
#include "widgets/StatusBadge.h"
#include "widgets/SvgIconHelper.h"

#include <QEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPen>
#include <QPushButton>

namespace CherryLink
{

/**
 * @brief Win11 Fluent 风格矢量自绘窗口控制按钮（46x36，高分屏 1.1px 抗锯齿精密矢量线条）
 */
class CaptionButton final : public QPushButton
{
public:
    enum class Kind
    {
        Minimize = 0,
        Maximize,
        Restore,
        Close
    };

    explicit CaptionButton(Kind kind, QWidget *parent = nullptr)
        : QPushButton(parent)
        , m_kind(kind)
    {
        setFixedSize(46, 36);
        setFocusPolicy(Qt::NoFocus);
        setCursor(Qt::ArrowCursor);
        setFlat(true);
    }

    void setKind(Kind kind)
    {
        if (m_kind != kind)
        {
            m_kind = kind;
            update();
        }
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);

        const ThemePalette &pal = ThemeManager::instance().palette();
        const bool dark = (pal.mode == ThemeMode::Dark);
        const bool hovered = underMouse();
        const bool pressed = isDown();

        if (m_kind == Kind::Close)
        {
            if (pressed)
            {
                p.fillRect(rect(), QColor(0xC5, 0x0F, 0x1F));
            }
            else if (hovered)
            {
                p.fillRect(rect(), QColor(0xE8, 0x11, 0x23));
            }
        }
        else
        {
            if (pressed)
            {
                p.fillRect(rect(), dark ? QColor(255, 255, 255, 28) : QColor(0, 0, 0, 24));
            }
            else if (hovered)
            {
                p.fillRect(rect(), dark ? QColor(255, 255, 255, 18) : QColor(0, 0, 0, 14));
            }
        }

        const QColor fg = (m_kind == Kind::Close && (hovered || pressed))
                              ? QColor(Qt::white)
                              : pal.textPrimary;

        QPen pen(fg, 1.15, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);

        const qreal cx = width() / 2.0;
        const qreal cy = height() / 2.0;

        switch (m_kind)
        {
        case Kind::Minimize:
        {
            p.setRenderHint(QPainter::Antialiasing, false);
            p.drawLine(QPointF(cx - 5.0, cy + 0.5), QPointF(cx + 5.0, cy + 0.5));
            break;
        }
        case Kind::Maximize:
        {
            p.setRenderHint(QPainter::Antialiasing, false);
            p.drawRect(QRectF(cx - 5.0, cy - 5.0, 10.0, 10.0));
            break;
        }
        case Kind::Restore:
        {
            p.setRenderHint(QPainter::Antialiasing, false);
            // Front window box
            p.drawRect(QRectF(cx - 5.0, cy - 3.0, 8.0, 8.0));
            // Back top-right window L-frame
            p.drawLine(QPointF(cx - 3.0, cy - 5.0), QPointF(cx + 5.0, cy - 5.0));
            p.drawLine(QPointF(cx + 5.0, cy - 5.0), QPointF(cx + 5.0, cy + 3.0));
            p.drawLine(QPointF(cx - 3.0, cy - 5.0), QPointF(cx - 3.0, cy - 3.0));
            p.drawLine(QPointF(cx + 3.0, cy + 3.0), QPointF(cx + 5.0, cy + 3.0));
            break;
        }
        case Kind::Close:
        {
            p.drawLine(QPointF(cx - 4.8, cy - 4.8), QPointF(cx + 4.8, cy + 4.8));
            p.drawLine(QPointF(cx + 4.8, cy - 4.8), QPointF(cx - 4.8, cy + 4.8));
            break;
        }
        }
    }

private:
    Kind m_kind;
};

TitleBar::TitleBar(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("TitleBar"));
    setAttribute(Qt::WA_StyledBackground, true);
    setFixedHeight(36);

    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(12, 0, 0, 0);
    layout->setSpacing(8);

    m_logoLabel = new QLabel(this);
    m_logoLabel->setFixedSize(20, 20);
    layout->addWidget(m_logoLabel);

    m_appNameLabel = new QLabel(QStringLiteral("CherryLink"), this);
    m_appNameLabel->setObjectName(QStringLiteral("TitleAppName"));
    layout->addWidget(m_appNameLabel);

    m_connBadge = new StatusBadge(this);
    layout->addWidget(m_connBadge);

    m_modeTagLabel = new QLabel(this);
    m_modeTagLabel->setObjectName(QStringLiteral("ModeTagLabel"));
    layout->addWidget(m_modeTagLabel);

    layout->addStretch(1);

    m_serialPopoutBtn = new QPushButton(this);
    m_serialPopoutBtn->setObjectName(QStringLiteral("TitleActionButton"));
    m_serialPopoutBtn->setCheckable(true);
    m_serialPopoutBtn->setIconSize(QSize(16, 16));
    layout->addWidget(m_serialPopoutBtn);

    m_langBtn = new QPushButton(this);
    m_langBtn->setObjectName(QStringLiteral("TitleActionButton"));
    m_langBtn->setIconSize(QSize(16, 16));
    layout->addWidget(m_langBtn);

    m_themeBtn = new QPushButton(this);
    m_themeBtn->setObjectName(QStringLiteral("TitleActionButton"));
    m_themeBtn->setIconSize(QSize(16, 16));
    layout->addWidget(m_themeBtn);

    layout->addSpacing(4);

    // Flush zero-gap Win11 Fluent caption buttons on top-right edge
    auto *captionLayout = new QHBoxLayout();
    captionLayout->setContentsMargins(0, 0, 0, 0);
    captionLayout->setSpacing(0);

    m_minBtn = new CaptionButton(CaptionButton::Kind::Minimize, this);
    m_minBtn->setObjectName(QStringLiteral("WinControlButton"));
    m_maxBtn = new CaptionButton(CaptionButton::Kind::Maximize, this);
    m_maxBtn->setObjectName(QStringLiteral("WinControlButton"));
    m_closeBtn = new CaptionButton(CaptionButton::Kind::Close, this);
    m_closeBtn->setObjectName(QStringLiteral("WinCloseButton"));

    captionLayout->addWidget(m_minBtn);
    captionLayout->addWidget(m_maxBtn);
    captionLayout->addWidget(m_closeBtn);
    layout->addLayout(captionLayout);

    connect(m_serialPopoutBtn, &QPushButton::clicked, this, &TitleBar::serialPopoutToggleRequested);
    connect(m_langBtn, &QPushButton::clicked, this, &TitleBar::languageToggleRequested);
    connect(m_themeBtn, &QPushButton::clicked, this, &TitleBar::themeToggleRequested);
    connect(m_minBtn, &QPushButton::clicked, this, &TitleBar::minimizeRequested);
    connect(m_maxBtn, &QPushButton::clicked, this, &TitleBar::maximizeToggleRequested);
    connect(m_closeBtn, &QPushButton::clicked, this, &TitleBar::closeRequested);

    connect(&ThemeManager::instance(), &ThemeManager::themeChanged, this, [this]() {
        refreshIcons();
        updateStatusDisplay();
    });

    retranslateUi();
    refreshIcons();
}

QPushButton *TitleBar::minimizeButton() const
{
    return m_minBtn;
}

QPushButton *TitleBar::maximizeButton() const
{
    return m_maxBtn;
}

QPushButton *TitleBar::closeButton() const
{
    return m_closeBtn;
}

void TitleBar::setDeviceState(DeviceState state, PinoutMode pinMode)
{
    m_deviceState = state;
    m_pinMode = pinMode;
    updateStatusDisplay();
}

void TitleBar::setDeviceTooltipInfo(const QString &serial, const QString &fwVersion)
{
    if (serial.isEmpty() && fwVersion.isEmpty())
    {
        m_connBadge->setToolTip(QString());
        return;
    }
    const QString tip = QStringLiteral("UID: %1\nFW: %2")
                            .arg(serial.isEmpty() ? QStringLiteral("--") : serial,
                                 fwVersion.isEmpty() ? QStringLiteral("unknown") : fwVersion);
    m_connBadge->setToolTip(tip);
}

void TitleBar::setMaximizedState(bool maximized)
{
    m_isMaximized = maximized;
    refreshIcons();
    m_maxBtn->setToolTip(m_isMaximized ? tr("Restore") : tr("Maximize"));
}

void TitleBar::setSerialFloating(bool floating)
{
    m_serialPopoutBtn->setChecked(floating);
}

QList<QWidget *> TitleBar::interactiveWidgets() const
{
    return {m_serialPopoutBtn, m_langBtn, m_themeBtn};
}

void TitleBar::changeEvent(QEvent *event)
{
    if (event && event->type() == QEvent::LanguageChange)
    {
        retranslateUi();
    }
    QWidget::changeEvent(event);
}

void TitleBar::retranslateUi()
{
    m_serialPopoutBtn->setText(tr("Pop-out Serial"));
    m_serialPopoutBtn->setToolTip(tr("Pop Out / Dock Serial Console Window"));
    m_langBtn->setText(TranslationManager::instance().currentLanguage() == Language::ZhCn
                           ? QStringLiteral("中文")
                           : QStringLiteral("EN"));
    m_langBtn->setToolTip(tr("Switch Language (中文 / EN)"));
    m_themeBtn->setToolTip(tr("Switch Light / Dark Theme"));
    m_minBtn->setToolTip(tr("Minimize"));
    m_maxBtn->setToolTip(m_isMaximized ? tr("Restore") : tr("Maximize"));
    m_closeBtn->setToolTip(tr("Close"));
    updateStatusDisplay();
}

void TitleBar::refreshIcons()
{
    const ThemePalette &pal = ThemeManager::instance().palette();

    m_logoLabel->setPixmap(SvgIconHelper::renderPixmap(
        QStringLiteral(":/icons/app-logo.svg"), QSize(20, 20), pal.accent, devicePixelRatioF()));
    m_serialPopoutBtn->setIcon(
        SvgIconHelper::tintedIcon(QStringLiteral(":/icons/popout.svg"), pal.textSecondary, QSize(16, 16)));
    m_langBtn->setIcon(
        SvgIconHelper::tintedIcon(QStringLiteral(":/icons/language.svg"), pal.textSecondary, QSize(16, 16)));
    m_themeBtn->setIcon(SvgIconHelper::tintedIcon(
        pal.mode == ThemeMode::Dark ? QStringLiteral(":/icons/theme-light.svg")
                                    : QStringLiteral(":/icons/theme-dark.svg"),
        pal.textSecondary,
        QSize(16, 16)));

    m_maxBtn->setKind(m_isMaximized ? CaptionButton::Kind::Restore : CaptionButton::Kind::Maximize);
    m_minBtn->update();
    m_maxBtn->update();
    m_closeBtn->update();
}

void TitleBar::updateStatusDisplay()
{
    const ThemePalette &pal = ThemeManager::instance().palette();
    auto applyPillStyle = [&](const QColor &bg, const QColor &fg, const QColor &border) {
        m_modeTagLabel->setStyleSheet(
            QStringLiteral("background-color: %1; color: %2; border: 1px solid %3; "
                           "border-radius: 10px; padding: 2px 10px; font-size: 11px; font-weight: 600;")
                .arg(bg.name(), fg.name(), border.name()));
    };

    if (m_deviceState == DeviceState::Disconnected)
    {
        m_connBadge->setStatus(StatusBadge::Tone::Neutral, tr("Disconnected"));
        m_modeTagLabel->setVisible(false);
        return;
    }

    m_modeTagLabel->setVisible(true);

    if (m_deviceState == DeviceState::UpgradeMode)
    {
        m_connBadge->setStatus(StatusBadge::Tone::Warning, tr("Connected"));
        m_modeTagLabel->setText(tr("Bootloader"));
        m_modeTagLabel->setToolTip(
            tr("Device is in WinUSB Bootloader mode waiting for firmware upgrade."));
        applyPillStyle(pal.warningSoft, pal.warning, pal.warning);
        return;
    }

    if (m_deviceState == DeviceState::Idle)
    {
        m_connBadge->setStatus(StatusBadge::Tone::Success, tr("Connected"));
        m_modeTagLabel->setText(tr("Pin: Hi-Z"));
        m_modeTagLabel->setToolTip(
            tr("CN1 physical pins are safely Hi-Z (high impedance). They switch automatically to SWD/JTAG or SPI/I2C during DAP or Flash operations and return to Hi-Z afterward."));
        applyPillStyle(pal.surfaceAltBg, pal.textSecondary, pal.border);
        return;
    }

    m_connBadge->setStatus(StatusBadge::Tone::Accent, tr("Connected"));
    const QString tag = pinoutModeTag(m_pinMode);
    m_modeTagLabel->setText(tr("Pin: %1").arg(tag));
    if (m_deviceState == DeviceState::FlashMode)
    {
        m_modeTagLabel->setToolTip(
            tr("CN1 pins are actively multiplexed for %1 programmer transfer.").arg(tag));
        applyPillStyle(pal.successSoft, pal.success, pal.success);
    }
    else
    {
        m_modeTagLabel->setToolTip(
            tr("CN1 pins are actively handed over to probe-rs sidecar in %1 debug mode.").arg(tag));
        applyPillStyle(pal.accentSoft, pal.accent, pal.accent);
    }
}

} // namespace CherryLink
