#include "widgets/PinoutDiagramWidget.h"

#include "app/ThemeManager.h"

#include <QEvent>
#include <QLabel>
#include <QPainter>
#include <QPaintEvent>
#include <QSvgRenderer>
#include <QVBoxLayout>
#include <QHBoxLayout>

namespace CherryLink
{

class PinoutDiagramWidget::SvgCanvas final : public QWidget
{
public:
    explicit SvgCanvas(QWidget *parent = nullptr)
        : QWidget(parent)
    {
        setMinimumSize(250, 295);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    }

    void setSvgContent(const QByteArray &svgBytes)
    {
        m_renderer.load(svgBytes);
        update();
    }

protected:
    void paintEvent(QPaintEvent *event) override
    {
        Q_UNUSED(event)
        if (!m_renderer.isValid())
        {
            return;
        }
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        painter.setRenderHint(QPainter::SmoothPixmapTransform, true);

        const QSizeF defaultSize = m_renderer.defaultSize();
        QRectF target(0.0, 0.0, width(), height());
        if (!defaultSize.isEmpty())
        {
            QSizeF scaled = defaultSize;
            scaled.scale(width(), height(), Qt::KeepAspectRatio);
            target = QRectF((width() - scaled.width()) / 2.0,
                            (height() - scaled.height()) / 2.0,
                            scaled.width(),
                            scaled.height());
        }
        m_renderer.render(&painter, target);
    }

private:
    QSvgRenderer m_renderer;
};

namespace
{
struct PinRole
{
    QString signal;
    QString kind; // "pwr", "gnd", "active", "uart", "hiz", "warn"
};

PinRole roleForPin(int pinNumber, PinoutMode mode, const QString &hiZText)
{
    switch (pinNumber)
    {
    case 1:
        return {QStringLiteral("VREF IN"), QStringLiteral("pwr")};
    case 2:
        return {QStringLiteral("5V OUT"), QStringLiteral("pwr")};
    case 3:
        return {QStringLiteral("3.3V OUT"), QStringLiteral("pwr")};
    case 5:
    case 6:
        return {QStringLiteral("GND"), QStringLiteral("gnd")};
    case 11:
        if (mode == PinoutMode::Isd2360)
        {
            return {QStringLiteral("RDY/BSYB"), QStringLiteral("warn")};
        }
        return {QStringLiteral("UART RX"), QStringLiteral("uart")};
    case 12:
        return {QStringLiteral("UART TX"), QStringLiteral("uart")};
    case 4:
        switch (mode)
        {
        case PinoutMode::Swd:
        case PinoutMode::Jtag:
            return {QStringLiteral("nRESET"), QStringLiteral("active")};
        case PinoutMode::Spi:
        case PinoutMode::I2c:
        case PinoutMode::Microwire:
        case PinoutMode::Isd2360:
            return {QStringLiteral("RESET (Ctrl)"), QStringLiteral("active")};
        case PinoutMode::Idle:
        default:
            return {hiZText, QStringLiteral("hiz")};
        }
    case 7:
        switch (mode)
        {
        case PinoutMode::Swd:
            return {QStringLiteral("SWCLK"), QStringLiteral("active")};
        case PinoutMode::Jtag:
            return {QStringLiteral("TCK"), QStringLiteral("active")};
        case PinoutMode::Spi:
        case PinoutMode::Isd2360:
            return {QStringLiteral("SCK (SPI2)"), QStringLiteral("active")};
        case PinoutMode::I2c:
            return {QStringLiteral("SCL (Pull-up)"), QStringLiteral("warn")};
        case PinoutMode::Microwire:
            return {QStringLiteral("SK"), QStringLiteral("active")};
        case PinoutMode::Idle:
        default:
            return {hiZText, QStringLiteral("hiz")};
        }
    case 8:
        switch (mode)
        {
        case PinoutMode::Swd:
            return {QStringLiteral("SWDIO"), QStringLiteral("active")};
        case PinoutMode::Jtag:
            return {QStringLiteral("TMS"), QStringLiteral("active")};
        case PinoutMode::Spi:
        case PinoutMode::Isd2360:
            return {QStringLiteral("CS# (Low)"), QStringLiteral("active")};
        case PinoutMode::I2c:
            return {QStringLiteral("SDA (Pull-up)"), QStringLiteral("warn")};
        case PinoutMode::Microwire:
            return {QStringLiteral("CS (High)"), QStringLiteral("active")};
        case PinoutMode::Idle:
        default:
            return {hiZText, QStringLiteral("hiz")};
        }
    case 9:
        switch (mode)
        {
        case PinoutMode::Jtag:
            return {QStringLiteral("TDI"), QStringLiteral("active")};
        case PinoutMode::Spi:
        case PinoutMode::Isd2360:
            return {QStringLiteral("MOSI / DI"), QStringLiteral("active")};
        case PinoutMode::Microwire:
            return {QStringLiteral("DI"), QStringLiteral("active")};
        case PinoutMode::Swd:
        case PinoutMode::I2c:
        case PinoutMode::Idle:
        default:
            return {hiZText, QStringLiteral("hiz")};
        }
    case 10:
        switch (mode)
        {
        case PinoutMode::Jtag:
            return {QStringLiteral("TDO"), QStringLiteral("active")};
        case PinoutMode::Spi:
        case PinoutMode::Isd2360:
            return {QStringLiteral("MISO / DO"), QStringLiteral("active")};
        case PinoutMode::Microwire:
            return {QStringLiteral("DO / RDY"), QStringLiteral("active")};
        case PinoutMode::Swd:
        case PinoutMode::I2c:
        case PinoutMode::Idle:
        default:
            return {hiZText, QStringLiteral("hiz")};
        }
    default:
        return {hiZText, QStringLiteral("hiz")};
    }
}
} // namespace

PinoutDiagramWidget::PinoutDiagramWidget(QWidget *parent)
    : QFrame(parent)
{
    setObjectName(QStringLiteral("CardPanel"));
    setMinimumWidth(275);
    setMaximumWidth(340);

    auto *rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(12, 12, 12, 12);
    rootLayout->setSpacing(8);

    auto *headerRow = new QHBoxLayout();
    headerRow->setContentsMargins(0, 0, 0, 0);
    m_titleLabel = new QLabel(this);
    m_titleLabel->setStyleSheet(QStringLiteral("font-weight: 600; font-size: 13px;"));
    m_modeBadge = new QLabel(this);
    m_modeBadge->setObjectName(QStringLiteral("ModeTagLabel"));
    headerRow->addWidget(m_titleLabel);
    headerRow->addStretch();
    headerRow->addWidget(m_modeBadge);
    rootLayout->addLayout(headerRow);

    m_canvas = new SvgCanvas(this);
    rootLayout->addWidget(m_canvas, 1);

    m_hintLabel = new QLabel(this);
    m_hintLabel->setObjectName(QStringLiteral("MutedLabel"));
    m_hintLabel->setWordWrap(true);
    rootLayout->addWidget(m_hintLabel);

    connect(&ThemeManager::instance(), &ThemeManager::themeChanged, this, [this]() { rebuildSvg(); });

    retranslateUi();
}

void PinoutDiagramWidget::setMode(PinoutMode mode)
{
    if (m_mode == mode)
    {
        return;
    }
    m_mode = mode;
    retranslateUi();
}

void PinoutDiagramWidget::changeEvent(QEvent *event)
{
    if (event && event->type() == QEvent::LanguageChange)
    {
        retranslateUi();
    }
    QFrame::changeEvent(event);
}

void PinoutDiagramWidget::retranslateUi()
{
    m_titleLabel->setText(tr("CN1 Pinout Multiplexing"));
    m_modeBadge->setText(tr("Mode: %1").arg(pinoutModeTag(m_mode)));

    if (m_mode == PinoutMode::I2c)
    {
        m_hintLabel->setText(
            tr("I2C mode requires external pull-up resistors (2.2k-10k) and VREF."));
        m_hintLabel->setStyleSheet(
            QStringLiteral("color: %1; font-size: 12px; font-weight: 600;")
                .arg(ThemeManager::instance().palette().warning.name()));
    }
    else if (m_mode == PinoutMode::Isd2360)
    {
        m_hintLabel->setText(
            tr("ISD2360 uses SPI Mode 3 (SCK/MOSI/MISO/CS#) + CN1.11 (UART RX) as RDY/BSYB; CDC UART pauses during programming."));
        m_hintLabel->setStyleSheet(
            QStringLiteral("color: %1; font-size: 12px; font-weight: 600;")
                .arg(ThemeManager::instance().palette().warning.name()));
    }
    else if (m_mode == PinoutMode::Idle)
    {
        m_hintLabel->setText(tr("All multiplexed signal pins are Hi-Z (Analog Input)."));
        m_hintLabel->setStyleSheet(QString());
    }
    else
    {
        m_hintLabel->setText(tr("Connect VREF to target I/O voltage before bus operations."));
        m_hintLabel->setStyleSheet(QString());
    }

    rebuildSvg();
}

void PinoutDiagramWidget::rebuildSvg()
{
    const ThemePalette &pal = ThemeManager::instance().palette();
    const QString hiZText = tr("Hi-Z");

    const QString bgHeader = pal.surfaceAltBg.name();
    const QString strokeHeader = pal.border.name();
    const QString textMain = pal.textPrimary.name();
    const QString textSub = pal.textMuted.name();

    auto colorForKind = [&](const QString &kind) -> QPair<QString, QString> {
        if (kind == QStringLiteral("pwr"))
        {
            return {pal.dangerSoft.name(), pal.danger.name()};
        }
        if (kind == QStringLiteral("gnd"))
        {
            return {pal.surfaceAltBg.name(), pal.textSecondary.name()};
        }
        if (kind == QStringLiteral("active"))
        {
            return {pal.accentSoft.name(), pal.accent.name()};
        }
        if (kind == QStringLiteral("uart"))
        {
            return {pal.successSoft.name(), pal.success.name()};
        }
        if (kind == QStringLiteral("warn"))
        {
            return {pal.warningSoft.name(), pal.warning.name()};
        }
        return {pal.surfaceBg.name(), pal.textMuted.name()};
    };

    static const char *kSilkNames[12] = {"VREF", "5V",  "3V3", "RST", "GND", "GND",
                                         "TCK",  "TMS", "TDI", "TDO", "RX",  "TX"};

    QString svg;
    svg += QStringLiteral(
               "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 320 330\">"
               "<rect x=\"114\" y=\"12\" width=\"92\" height=\"304\" rx=\"10\" "
               "fill=\"%1\" stroke=\"%2\" stroke-width=\"1.6\"/>"
               "<text x=\"160\" y=\"30\" text-anchor=\"middle\" font-family=\"Segoe UI, sans-serif\" "
               "font-size=\"10\" font-weight=\"600\" fill=\"%3\">CN1 (2x6)</text>")
               .arg(bgHeader, strokeHeader, textSub);

    for (int row = 0; row < 6; ++row)
    {
        const int leftPin = row * 2 + 1;  // 1, 3, 5, 7, 9, 11
        const int rightPin = row * 2 + 2; // 2, 4, 6, 8, 10, 12
        const int cy = 58 + row * 44;

        const PinRole leftRole = roleForPin(leftPin, m_mode, hiZText);
        const PinRole rightRole = roleForPin(rightPin, m_mode, hiZText);
        const auto [leftFill, leftStroke] = colorForKind(leftRole.kind);
        const auto [rightFill, rightStroke] = colorForKind(rightRole.kind);

        // Left signal pill + wire + pin pad
        svg += QStringLiteral(
                   "<rect x=\"6\" y=\"%1\" width=\"100\" height=\"26\" rx=\"6\" "
                   "fill=\"%2\" stroke=\"%3\" stroke-width=\"1.2\"/>"
                   "<text x=\"56\" y=\"%4\" text-anchor=\"middle\" "
                   "font-family=\"Segoe UI, sans-serif\" font-size=\"10.5\" font-weight=\"600\" "
                   "fill=\"%3\">%5</text>"
                   "<line x1=\"106\" y1=\"%6\" x2=\"126\" y2=\"%6\" stroke=\"%3\" stroke-width=\"1.5\"/>"
                   "<circle cx=\"136\" cy=\"%6\" r=\"9\" fill=\"%2\" stroke=\"%3\" stroke-width=\"1.6\"/>"
                   "<text x=\"136\" y=\"%7\" text-anchor=\"middle\" "
                   "font-family=\"Segoe UI, sans-serif\" font-size=\"9.5\" font-weight=\"700\" "
                   "fill=\"%8\">%9</text>"
                   "<text x=\"153\" y=\"%7\" text-anchor=\"end\" "
                   "font-family=\"Consolas, monospace\" font-size=\"8.5\" fill=\"%10\">%11</text>")
                   .arg(cy - 13)
                   .arg(leftFill, leftStroke)
                   .arg(cy + 4)
                   .arg(leftRole.signal.toHtmlEscaped())
                   .arg(cy)
                   .arg(cy + 3)
                   .arg(textMain)
                   .arg(leftPin)
                   .arg(textSub)
                   .arg(QLatin1String(kSilkNames[leftPin - 1]));

        // Right pin pad + wire + signal pill
        svg += QStringLiteral(
                   "<text x=\"167\" y=\"%1\" text-anchor=\"start\" "
                   "font-family=\"Consolas, monospace\" font-size=\"8.5\" fill=\"%2\">%3</text>"
                   "<circle cx=\"184\" cy=\"%4\" r=\"9\" fill=\"%5\" stroke=\"%6\" stroke-width=\"1.6\"/>"
                   "<text x=\"184\" y=\"%1\" text-anchor=\"middle\" "
                   "font-family=\"Segoe UI, sans-serif\" font-size=\"9.5\" font-weight=\"700\" "
                   "fill=\"%7\">%8</text>"
                   "<line x1=\"194\" y1=\"%4\" x2=\"214\" y2=\"%4\" stroke=\"%6\" stroke-width=\"1.5\"/>"
                   "<rect x=\"214\" y=\"%9\" width=\"100\" height=\"26\" rx=\"6\" "
                   "fill=\"%5\" stroke=\"%6\" stroke-width=\"1.2\"/>"
                   "<text x=\"264\" y=\"%10\" text-anchor=\"middle\" "
                   "font-family=\"Segoe UI, sans-serif\" font-size=\"10.5\" font-weight=\"600\" "
                   "fill=\"%6\">%11</text>")
                   .arg(cy + 3)
                   .arg(textSub)
                   .arg(QLatin1String(kSilkNames[rightPin - 1]))
                   .arg(cy)
                   .arg(rightFill, rightStroke)
                   .arg(textMain)
                   .arg(rightPin)
                   .arg(cy - 13)
                   .arg(cy + 4)
                   .arg(rightRole.signal.toHtmlEscaped());
    }

    svg += QStringLiteral("</svg>");
    m_canvas->setSvgContent(svg.toUtf8());
}

} // namespace CherryLink
