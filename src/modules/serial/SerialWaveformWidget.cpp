#include "modules/serial/SerialWaveformWidget.h"

#include "app/ThemeManager.h"

#include <QCoreApplication>
#include <QFile>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPaintEvent>
#include <QTextStream>
#include <QTimer>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>

namespace CherryLink
{
namespace
{
constexpr int kMaxHistoryPoints = 10000;

QString trSerial(const char *src)
{
    return QCoreApplication::translate("CherryLink::SerialPanel", src);
}
} // namespace

SerialWaveformWidget::SerialWaveformWidget(QWidget *parent)
    : QWidget(parent)
    , m_repaintTimer(new QTimer(this))
{
    m_visible.fill(true);
    setMouseTracking(true);
    setMinimumHeight(200);

    m_repaintTimer->setInterval(33);
    connect(m_repaintTimer, &QTimer::timeout, this, [this]() {
        if (m_dirty)
        {
            m_dirty = false;
            update();
        }
    });
    m_repaintTimer->start();
}

void SerialWaveformWidget::setProtocol(WaveformProtocol proto)
{
    m_parser.setProtocol(proto);
}

void SerialWaveformWidget::setWindowPoints(int points)
{
    m_windowPoints = qBound(50, points, kMaxHistoryPoints);
    update();
}

void SerialWaveformWidget::setAutoScaleY(bool enabled)
{
    if (m_autoScaleY != enabled)
    {
        m_autoScaleY = enabled;
        emit autoScaleYChanged(enabled);
        update();
    }
}

void SerialWaveformWidget::setPaused(bool paused)
{
    m_paused = paused;
}

void SerialWaveformWidget::clearData()
{
    m_parser.clear();
    for (auto &ch : m_channels)
    {
        ch.clear();
    }
    m_activeChannels = 0;
    m_totalSamples = 0;
    m_dirty = false;
    emit sampleCountChanged(0, 0);
    update();
}

void SerialWaveformWidget::feedData(const QByteArray &chunk)
{
    if (m_paused || chunk.isEmpty())
    {
        return;
    }
    const QVector<QVector<double>> rows = m_parser.feed(chunk);
    if (rows.isEmpty())
    {
        return;
    }

    int maxCh = m_activeChannels;
    for (const QVector<double> &row : rows)
    {
        maxCh = qMax(maxCh, static_cast<int>(row.size()));
    }
    maxCh = qMin(maxCh, WaveformStreamParser::kMaxChannels);

    // Keep all active channels aligned in sample length
    if (maxCh > m_activeChannels)
    {
        const int existingLen = (m_activeChannels > 0) ? m_channels[0].size() : 0;
        for (int c = m_activeChannels; c < maxCh; ++c)
        {
            m_channels[c].fill(0.0, existingLen);
        }
        m_activeChannels = maxCh;
    }

    for (const QVector<double> &row : rows)
    {
        for (int c = 0; c < m_activeChannels; ++c)
        {
            const double val = (c < row.size())
                                   ? row[c]
                                   : (m_channels[c].isEmpty() ? 0.0 : m_channels[c].last());
            m_channels[c].push_back(val);
            if (m_channels[c].size() > kMaxHistoryPoints)
            {
                m_channels[c].remove(0, m_channels[c].size() - kMaxHistoryPoints);
            }
        }
        ++m_totalSamples;
    }

    m_dirty = true;
    emit sampleCountChanged(m_activeChannels, m_totalSamples);
}

bool SerialWaveformWidget::exportCsv(const QString &filePath, QString *errorOut) const
{
    if (m_activeChannels <= 0 || m_channels[0].isEmpty())
    {
        if (errorOut)
        {
            *errorOut = trSerial("No waveform samples to export.");
        }
        return false;
    }
    QFile f(filePath);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
    {
        if (errorOut)
        {
            *errorOut = f.errorString();
        }
        return false;
    }
    QTextStream out(&f);
    out << "sample";
    for (int c = 0; c < m_activeChannels; ++c)
    {
        out << ",ch" << (c + 1);
    }
    out << '\n';

    const int n = m_channels[0].size();
    for (int i = 0; i < n; ++i)
    {
        out << i;
        for (int c = 0; c < m_activeChannels; ++c)
        {
            out << ',' << QString::number(m_channels[c].at(i), 'g', 8);
        }
        out << '\n';
    }
    return true;
}

QColor SerialWaveformWidget::channelColor(int idx) const
{
    static const QColor kColors[] = {
        QColor(0x3B, 0x82, 0xF6), // blue
        QColor(0x10, 0xB9, 0x81), // emerald
        QColor(0xF5, 0x9E, 0x0B), // amber
        QColor(0xEF, 0x44, 0x44), // red
        QColor(0xA8, 0x55, 0xF7), // purple
        QColor(0x06, 0xB6, 0xD4), // cyan
        QColor(0xEC, 0x48, 0x99), // pink
        QColor(0x84, 0xCC, 0x16), // lime
        QColor(0xF9, 0x73, 0x16), // orange
        QColor(0x63, 0x66, 0xF1), // indigo
        QColor(0x14, 0xB8, 0xA6), // teal
        QColor(0xE1, 0x1D, 0x48), // rose
    };
    return kColors[idx % 12];
}

void SerialWaveformWidget::computeAutoYBounds(int startIdx, int endIdx, double &minOut,
                                              double &maxOut) const
{
    bool found = false;
    double lo = 0.0;
    double hi = 0.0;
    for (int c = 0; c < m_activeChannels; ++c)
    {
        if (!m_visible[c])
        {
            continue;
        }
        const auto &vec = m_channels[c];
        for (int i = startIdx; i < endIdx && i < vec.size(); ++i)
        {
            const double v = vec.at(i);
            if (!found)
            {
                lo = hi = v;
                found = true;
            }
            else
            {
                lo = qMin(lo, v);
                hi = qMax(hi, v);
            }
        }
    }
    if (!found)
    {
        minOut = -1.0;
        maxOut = 1.0;
        return;
    }
    double span = hi - lo;
    if (span < 1e-6)
    {
        const double pad = qMax(1.0, std::abs(hi) * 0.1);
        minOut = lo - pad;
        maxOut = hi + pad;
    }
    else
    {
        const double pad = span * 0.1;
        minOut = lo - pad;
        maxOut = hi + pad;
    }
}

void SerialWaveformWidget::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event)
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    const ThemePalette &pal = ThemeManager::instance().palette();
    p.fillRect(rect(), pal.terminalBg);

    m_legendChips.clear();
    const int w = width();
    const int h = height();
    if (w < 120 || h < 80)
    {
        return;
    }

    // Top legend strip (clickable channel toggles)
    QFont legendFont = font();
    legendFont.setPointSize(9);
    p.setFont(legendFont);
    QFontMetrics fm(legendFont);

    int lx = 64;
    int ly = 8;
    const int chipH = 22;
    for (int c = 0; c < m_activeChannels; ++c)
    {
        const QString latestStr =
            m_channels[c].isEmpty()
                ? QStringLiteral("--")
                : QString::number(m_channels[c].last(), 'g', 5);
        const QString text = QStringLiteral("CH%1: %2").arg(c + 1).arg(latestStr);
        const int chipW = fm.horizontalAdvance(text) + 26;
        if (lx + chipW > w - 16 && lx > 64)
        {
            lx = 64;
            ly += chipH + 4;
        }
        QRectF r(lx, ly, chipW, chipH);
        m_legendChips.push_back({c, r});

        const QColor col = channelColor(c);
        p.setPen(m_visible[c] ? col : pal.border);
        p.setBrush(m_visible[c] ? QColor(col.red(), col.green(), col.blue(), 36) : Qt::transparent);
        p.drawRoundedRect(r, 4, 4);

        p.setBrush(m_visible[c] ? col : pal.textMuted);
        p.setPen(Qt::NoPen);
        p.drawEllipse(QRectF(r.left() + 6, r.center().y() - 4, 8, 8));

        p.setPen(m_visible[c] ? pal.terminalFg : pal.textMuted);
        p.drawText(r.adjusted(18, 0, -4, 0), Qt::AlignVCenter | Qt::AlignLeft, text);
        lx += chipW + 6;
    }

    const int topPad = (m_activeChannels > 0) ? (ly + chipH + 8) : 14;
    const QRectF plotRect(64, topPad, qMax(20, w - 80), qMax(20, h - topPad - 28));

    // Empty placeholder
    const int nSamples = (m_activeChannels > 0) ? m_channels[0].size() : 0;
    if (m_activeChannels == 0 || nSamples == 0)
    {
        p.setPen(pal.textMuted);
        const QString msg =
            (m_parser.protocol() == WaveformProtocol::FireWater)
                ? trSerial("Waiting for waveform data (FireWater: e.g. ch:1.2,3.4\\n)...")
                : trSerial("Waiting for waveform data (JustFloat: N floats + 00 00 80 7F tail)...");
        p.drawText(plotRect, Qt::AlignCenter, msg);
        return;
    }

    const int startIdx = qMax(0, nSamples - m_windowPoints);
    const int count = nSamples - startIdx;

    if (m_autoScaleY)
    {
        computeAutoYBounds(startIdx, nSamples, m_yMin, m_yMax);
    }
    const double yMin = m_yMin;
    const double yMax = (m_yMax > m_yMin + 1e-12) ? m_yMax : (m_yMin + 1.0);
    const double ySpan = yMax - yMin;

    // Grid + Y axis labels
    constexpr int kRows = 4;
    constexpr int kCols = 5;
    QPen gridPen(pal.border);
    gridPen.setStyle(Qt::DashLine);
    p.setPen(gridPen);
    for (int r = 0; r <= kRows; ++r)
    {
        const double y = plotRect.top() + (plotRect.height() * r) / kRows;
        p.drawLine(QPointF(plotRect.left(), y), QPointF(plotRect.right(), y));
    }
    for (int c = 0; c <= kCols; ++c)
    {
        const double x = plotRect.left() + (plotRect.width() * c) / kCols;
        p.drawLine(QPointF(x, plotRect.top()), QPointF(x, plotRect.bottom()));
    }
    p.setPen(pal.border);
    p.drawRect(plotRect);

    p.setPen(pal.textMuted);
    for (int r = 0; r <= kRows; ++r)
    {
        const double val = yMax - (ySpan * r) / kRows;
        const double y = plotRect.top() + (plotRect.height() * r) / kRows;
        p.drawText(QRectF(4, y - 9, 54, 18), Qt::AlignRight | Qt::AlignVCenter,
                   QString::number(val, 'g', 4));
    }

    // X axis sample index labels
    const quint64 firstAbs = (m_totalSamples > static_cast<quint64>(nSamples))
                                 ? (m_totalSamples - static_cast<quint64>(nSamples) +
                                    static_cast<quint64>(startIdx))
                                 : static_cast<quint64>(startIdx);
    p.drawText(QRectF(plotRect.left(), plotRect.bottom() + 4, 120, 18),
               Qt::AlignLeft | Qt::AlignVCenter, QString::number(firstAbs));
    p.drawText(QRectF(plotRect.right() - 120, plotRect.bottom() + 4, 120, 18),
               Qt::AlignRight | Qt::AlignVCenter,
               QString::number(m_totalSamples > 0 ? m_totalSamples - 1 : 0));

    // Plot curves clipped to plotRect
    p.save();
    p.setClipRect(plotRect);
    const double xStep = (count > 1) ? (plotRect.width() / static_cast<double>(count - 1)) : 0.0;
    for (int c = 0; c < m_activeChannels; ++c)
    {
        if (!m_visible[c])
        {
            continue;
        }
        const auto &vec = m_channels[c];
        QPainterPath path;
        for (int k = 0; k < count && (startIdx + k) < vec.size(); ++k)
        {
            const double x = plotRect.left() + k * xStep;
            const double normY = (vec.at(startIdx + k) - yMin) / ySpan;
            const double y = plotRect.bottom() - normY * plotRect.height();
            if (k == 0)
            {
                path.moveTo(x, y);
            }
            else
            {
                path.lineTo(x, y);
            }
        }
        QPen pen(channelColor(c), 1.8);
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);
        p.drawPath(path);
    }
    p.restore();
}

void SerialWaveformWidget::wheelEvent(QWheelEvent *event)
{
    const double dy = event->angleDelta().y();
    if (std::abs(dy) < 1.0)
    {
        QWidget::wheelEvent(event);
        return;
    }
    if (m_autoScaleY)
    {
        m_autoScaleY = false;
        emit autoScaleYChanged(false);
    }
    const double factor = (dy > 0.0) ? 0.85 : 1.18;
    const double center = 0.5 * (m_yMin + m_yMax);
    const double halfSpan = qMax(1e-5, 0.5 * (m_yMax - m_yMin) * factor);
    m_yMin = center - halfSpan;
    m_yMax = center + halfSpan;
    update();
    event->accept();
}

void SerialWaveformWidget::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton)
    {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
        const QPointF pos = event->position();
#else
        const QPointF pos = event->localPos();
#endif
        for (const LegendChip &chip : m_legendChips)
        {
            if (chip.rect.contains(pos))
            {
                m_visible[chip.channel] = !m_visible[chip.channel];
                update();
                return;
            }
        }
        m_dragging = true;
        m_lastDragPos = pos;
        setCursor(Qt::ClosedHandCursor);
    }
    QWidget::mousePressEvent(event);
}

void SerialWaveformWidget::mouseMoveEvent(QMouseEvent *event)
{
    if (m_dragging)
    {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
        const QPointF pos = event->position();
#else
        const QPointF pos = event->localPos();
#endif
        const double dy = pos.y() - m_lastDragPos.y();
        m_lastDragPos = pos;
        if (m_autoScaleY)
        {
            m_autoScaleY = false;
            emit autoScaleYChanged(false);
        }
        const double span = m_yMax - m_yMin;
        const double plotH = qMax(40.0, static_cast<double>(height() - 60));
        const double delta = (dy / plotH) * span;
        m_yMin += delta;
        m_yMax += delta;
        update();
    }
    QWidget::mouseMoveEvent(event);
}

void SerialWaveformWidget::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton && m_dragging)
    {
        m_dragging = false;
        unsetCursor();
    }
    QWidget::mouseReleaseEvent(event);
}

} // namespace CherryLink
