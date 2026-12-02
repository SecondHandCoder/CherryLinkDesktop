#pragma once

#include <QAbstractScrollArea>
#include <QPoint>
#include <QString>

namespace CherryLink
{
class SerialLogBuffer;

/**
 * @brief Printf 模式高性能虚拟滚动日志视图（纯 QPainter 可视区域渲染，支持 10 万+ 行零卡顿）
 */
class PrintfLogView final : public QAbstractScrollArea
{
    Q_OBJECT

public:
    explicit PrintfLogView(SerialLogBuffer *buffer, QWidget *parent = nullptr);
    ~PrintfLogView() override = default;

    void setShowTimestamp(bool show);
    bool showTimestamp() const { return m_showTimestamp; }

    void setAutoScroll(bool enabled);
    bool autoScroll() const { return m_autoScroll; }

    void notifyBufferUpdated();
    void resetView();

public slots:
    void copySelection();
    void selectAllLines();

signals:
    void autoScrollChanged(bool enabled);
    void clearRequested();

protected:
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;
    void changeEvent(QEvent *event) override;

private:
    struct DocPos
    {
        int row = -1;
        int col = 0;

        bool isValid() const { return row >= 0; }
        bool operator==(const DocPos &other) const { return row == other.row && col == other.col; }
        bool operator<(const DocPos &other) const
        {
            return (row < other.row) || (row == other.row && col < other.col);
        }
    };

    void updateFontMetrics();
    void updateScrollBars();
    QString renderedRowText(int visibleRow, int *tsPrefixLenOut = nullptr) const;
    DocPos hitTest(const QPoint &viewportPos) const;
    bool hasSelection() const;
    void normalizedSelection(DocPos &startOut, DocPos &endOut) const;
    QColor ansiColor(int8_t idx) const;

    SerialLogBuffer *m_buffer = nullptr;
    bool m_showTimestamp = true;
    bool m_autoScroll = true;

    QFont m_monoFont;
    int m_lineHeight = 18;
    int m_ascent = 14;
    int m_charWidth = 8;
    int m_leftPad = 10;
    int m_maxPixelWidth = 0;

    bool m_selecting = false;
    DocPos m_selAnchor;
    DocPos m_selCursor;
    bool m_programmaticScroll = false;
};

} // namespace CherryLink
