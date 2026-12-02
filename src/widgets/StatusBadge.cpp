#include "widgets/StatusBadge.h"

#include "app/ThemeManager.h"

#include <QFontMetrics>
#include <QPainter>
#include <QPaintEvent>

namespace CherryLink
{

StatusBadge::StatusBadge(QWidget *parent)
    : QWidget(parent)
{
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    connect(&ThemeManager::instance(), &ThemeManager::themeChanged, this, [this]() { update(); });
}

void StatusBadge::setStatus(Tone tone, const QString &text)
{
    m_tone = tone;
    m_text = text;
    updateGeometry();
    update();
}

QSize StatusBadge::sizeHint() const
{
    const QFontMetrics fm(font());
    const int textW = fm.horizontalAdvance(m_text);
    return QSize(textW + 28, qMax(22, fm.height() + 8));
}

QSize StatusBadge::minimumSizeHint() const
{
    return sizeHint();
}

void StatusBadge::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event)
    const ThemePalette &pal = ThemeManager::instance().palette();

    QColor bgColor = pal.surfaceAltBg;
    QColor borderColor = pal.border;
    QColor dotColor = pal.textMuted;
    QColor textColor = pal.textSecondary;

    switch (m_tone)
    {
    case Tone::Success:
        bgColor = pal.successSoft;
        borderColor = pal.success.lighter(135);
        dotColor = pal.success;
        textColor = pal.success;
        break;
    case Tone::Accent:
        bgColor = pal.accentSoft;
        borderColor = pal.accent.lighter(135);
        dotColor = pal.accent;
        textColor = pal.accent;
        break;
    case Tone::Warning:
        bgColor = pal.warningSoft;
        borderColor = pal.warning.lighter(135);
        dotColor = pal.warning;
        textColor = pal.warning;
        break;
    case Tone::Danger:
        bgColor = pal.dangerSoft;
        borderColor = pal.danger.lighter(135);
        dotColor = pal.danger;
        textColor = pal.danger;
        break;
    case Tone::Neutral:
    default:
        break;
    }

    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    const qreal radius = r.height() / 2.0;

    p.setPen(QPen(borderColor, 1.0));
    p.setBrush(bgColor);
    p.drawRoundedRect(r, radius, radius);

    const qreal dotDiameter = 7.0;
    const QRectF dotRect(10.0, (height() - dotDiameter) / 2.0, dotDiameter, dotDiameter);
    p.setPen(Qt::NoPen);
    p.setBrush(dotColor);
    p.drawEllipse(dotRect);

    p.setPen(textColor);
    QFont f = font();
    f.setPointSizeF(qMax(8.5, f.pointSizeF()));
    f.setWeight(QFont::DemiBold);
    p.setFont(f);
    p.drawText(QRectF(21.0, 0.0, width() - 28.0, height()),
               Qt::AlignVCenter | Qt::AlignLeft,
               m_text);
}

} // namespace CherryLink
