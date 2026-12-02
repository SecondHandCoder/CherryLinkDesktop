#pragma once

#include "modules/serial/Vt100Screen.h"

#include <QAbstractScrollArea>
#include <QByteArray>
#include <QFont>

class QTimer;

namespace CherryLink
{

/**
 * @brief 自绘 QPainter VT100/ANSI 交互终端控件（支持回滚、光标闪烁、IME、键盘/鼠标交互与真彩色）
 */
class Vt100TerminalWidget final : public QAbstractScrollArea
{
    Q_OBJECT

public:
    explicit Vt100TerminalWidget(QWidget *parent = nullptr);
    ~Vt100TerminalWidget() override = default;

    void feedData(const QByteArray &data);
    void clearScreen();
    void resetTerminal();

    void setLocalEcho(bool enabled) { m_localEcho = enabled; }
    bool localEcho() const { return m_localEcho; }

public slots:
    void copySelection();
    void pasteClipboard();

signals:
    void rawInputGenerated(const QByteArray &bytes);

protected:
    bool event(QEvent *e) override;
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void inputMethodEvent(QInputMethodEvent *event) override;
    QVariant inputMethodQuery(Qt::InputMethodQuery query) const override;
    void focusInEvent(QFocusEvent *event) override;
    void focusOutEvent(QFocusEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;

private:
    struct GridPos
    {
        int totalRow = -1;
        int col = 0;

        bool isValid() const { return totalRow >= 0; }
        bool operator==(const GridPos &other) const
        {
            return totalRow == other.totalRow && col == other.col;
        }
        bool operator<(const GridPos &other) const
        {
            return (totalRow < other.totalRow) ||
                   (totalRow == other.totalRow && col < other.col);
        }
    };

    void updateFontMetrics();
    void recalcGridSize();
    void updateScrollBar(bool stickBottom);
    QColor resolveColor(const Vt100Screen::CellColor &color, bool isFg, bool boldOrBright) const;
    GridPos hitTest(const QPoint &viewportPos) const;
    bool hasSelection() const;
    void normalizedSelection(GridPos &startOut, GridPos &endOut) const;
    void emitInputBytes(const QByteArray &bytes);

    Vt100Screen m_screen;
    QFont m_font;
    int m_cellWidth = 8;
    int m_cellHeight = 18;
    int m_ascent = 14;
    int m_marginX = 8;
    int m_marginY = 6;

    QTimer *m_blinkTimer = nullptr;
    bool m_cursorBlinkOn = true;
    bool m_localEcho = false;
    bool m_programmaticScroll = false;

    bool m_selecting = false;
    GridPos m_selAnchor;
    GridPos m_selCursor;
};

} // namespace CherryLink
