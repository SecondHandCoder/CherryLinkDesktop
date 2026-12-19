#pragma once

#include "modules/serial/SerialProtocolHelpers.h"

#include <QColor>
#include <QPointF>
#include <QRectF>
#include <QVector>
#include <QWidget>
#include <array>

class QMouseEvent;
class QPaintEvent;
class QTimer;
class QWheelEvent;

namespace CherryLink
{

/**
 * @brief 基于 QPainter 的串口实时多通道波形绘图控件（支持 FireWater / JustFloat、图例点击开关、滚轮缩放、CSV 导出）
 */
class SerialWaveformWidget final : public QWidget
{
    Q_OBJECT

public:
    explicit SerialWaveformWidget(QWidget *parent = nullptr);

    void setProtocol(WaveformProtocol proto);
    WaveformProtocol protocol() const { return m_parser.protocol(); }

    void setWindowPoints(int points);
    int windowPoints() const { return m_windowPoints; }

    void setAutoScaleY(bool enabled);
    bool autoScaleY() const { return m_autoScaleY; }

    void setPaused(bool paused);
    bool isPaused() const { return m_paused; }

    void clearData();
    void feedData(const QByteArray &chunk);
    bool exportCsv(const QString &filePath, QString *errorOut = nullptr) const;
    bool hasData() const { return m_activeChannels > 0; }

signals:
    void autoScaleYChanged(bool enabled);
    void sampleCountChanged(int activeChannels, quint64 totalSamples);

protected:
    void paintEvent(QPaintEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;

private:
    struct LegendChip
    {
        int channel = 0;
        QRectF rect;
    };

    void computeAutoYBounds(int startIdx, int endIdx, double &minOut, double &maxOut) const;
    QColor channelColor(int idx) const;

    WaveformStreamParser m_parser;
    std::array<QVector<double>, WaveformStreamParser::kMaxChannels> m_channels;
    std::array<bool, WaveformStreamParser::kMaxChannels> m_visible {};
    int m_activeChannels = 0;
    quint64 m_totalSamples = 0;
    int m_windowPoints = 500;
    bool m_autoScaleY = true;
    double m_yMin = -1.0;
    double m_yMax = 1.0;
    bool m_paused = false;
    bool m_dirty = false;
    bool m_dragging = false;
    QPointF m_lastDragPos;
    QVector<LegendChip> m_legendChips;
    QTimer *m_repaintTimer = nullptr;
};

} // namespace CherryLink
