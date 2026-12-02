#include "modules/serial/Vt100TerminalWidget.h"

#include "app/ThemeManager.h"

#include <QApplication>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QFocusEvent>
#include <QFontDatabase>
#include <QFontMetrics>
#include <QInputMethodEvent>
#include <QKeyEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QResizeEvent>
#include <QScrollBar>
#include <QTimer>

namespace CherryLink
{
namespace
{

QFont pickTerminalFont()
{
    const QStringList candidates = {QStringLiteral("Cascadia Mono"),
                                    QStringLiteral("JetBrains Mono"),
                                    QStringLiteral("Consolas"),
                                    QStringLiteral("DejaVu Sans Mono"),
                                    QStringLiteral("Noto Sans Mono")};
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    const QStringList available = QFontDatabase::families();
#else
    const QStringList available = QFontDatabase().families();
#endif
    QFont font = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    for (const QString &name : candidates)
    {
        if (available.contains(name, Qt::CaseInsensitive))
        {
            font.setFamily(name);
            break;
        }
    }
    font.setPointSize(10);
    font.setStyleHint(QFont::Monospace);
    return font;
}

QColor xterm256Color(uint8_t idx, bool darkTheme)
{
    static const QColor kDarkAnsi16[16] = {
        QColor(0x33, 0x41, 0x55), QColor(0xEF, 0x44, 0x44), QColor(0x22, 0xC5, 0x5E),
        QColor(0xEA, 0xB3, 0x08), QColor(0x3B, 0x82, 0xF6), QColor(0xA8, 0x55, 0xF7),
        QColor(0x06, 0xB6, 0xD4), QColor(0xE2, 0xE8, 0xF0), QColor(0x64, 0x74, 0x8B),
        QColor(0xF8, 0x71, 0x71), QColor(0x4A, 0xDE, 0x80), QColor(0xFA, 0xCC, 0x15),
        QColor(0x60, 0xA5, 0xFA), QColor(0xC0, 0x84, 0xFC), QColor(0x22, 0xD3, 0xEE),
        QColor(0xFF, 0xFF, 0xFF)};
    static const QColor kLightAnsi16[16] = {
        QColor(0x1E, 0x29, 0x3B), QColor(0xDC, 0x26, 0x26), QColor(0x16, 0xA3, 0x4A),
        QColor(0xCA, 0x8A, 0x04), QColor(0x25, 0x63, 0xEB), QColor(0x93, 0x33, 0xEA),
        QColor(0x08, 0x91, 0xB2), QColor(0x47, 0x55, 0x69), QColor(0x64, 0x74, 0x8B),
        QColor(0xEF, 0x44, 0x44), QColor(0x22, 0xC5, 0x5E), QColor(0xD9, 0x77, 0x06),
        QColor(0x3B, 0x82, 0xF6), QColor(0xA8, 0x55, 0xF7), QColor(0x06, 0xB6, 0xD4),
        QColor(0x0F, 0x17, 0x2A)};

    if (idx < 16)
    {
        return darkTheme ? kDarkAnsi16[idx] : kLightAnsi16[idx];
    }
    if (idx >= 232)
    {
        const int v = 8 + (idx - 232) * 10;
        return QColor(v, v, v);
    }
    const int n = idx - 16;
    const int rIdx = n / 36;
    const int gIdx = (n % 36) / 6;
    const int bIdx = n % 6;
    auto comp = [](int i) -> int { return (i == 0) ? 0 : (55 + i * 40); };
    return QColor(comp(rIdx), comp(gIdx), comp(bIdx));
}

} // namespace

Vt100TerminalWidget::Vt100TerminalWidget(QWidget *parent)
    : QAbstractScrollArea(parent)
    , m_screen(100, 30, 5000)
{
    setFrameShape(QFrame::NoFrame);
    setFocusPolicy(Qt::StrongFocus);
    setAttribute(Qt::WA_InputMethodEnabled, true);
    viewport()->setCursor(Qt::IBeamCursor);
    viewport()->setAutoFillBackground(false);

    updateFontMetrics();

    m_screen.setReplyCallback([this](const QByteArray &reply) {
        emit rawInputGenerated(reply);
    });

    m_blinkTimer = new QTimer(this);
    m_blinkTimer->setInterval(530);
    connect(m_blinkTimer, &QTimer::timeout, this, [this]() {
        if (hasFocus())
        {
            m_cursorBlinkOn = !m_cursorBlinkOn;
            viewport()->update();
        }
    });
    m_blinkTimer->start();

    connect(&ThemeManager::instance(), &ThemeManager::themeChanged, this, [this]() {
        viewport()->update();
    });

    recalcGridSize();
}

void Vt100TerminalWidget::updateFontMetrics()
{
    m_font = pickTerminalFont();
    const QFontMetrics fm(m_font);
    m_cellWidth = qMax(7, fm.horizontalAdvance(QLatin1Char('M')));
    m_cellHeight = qMax(16, fm.height() + 4);
    m_ascent = fm.ascent() + 2;
    verticalScrollBar()->setSingleStep(1);
}

void Vt100TerminalWidget::recalcGridSize()
{
    const int availW = qMax(m_cellWidth * 20, viewport()->width() - m_marginX * 2);
    const int availH = qMax(m_cellHeight * 6, viewport()->height() - m_marginY * 2);
    const int cols = qMax(20, availW / m_cellWidth);
    const int rows = qMax(6, availH / m_cellHeight);
    m_screen.resize(cols, rows);
    updateScrollBar(true);
}

void Vt100TerminalWidget::updateScrollBar(bool stickBottom)
{
    const int sb = m_screen.scrollbackSize();
    const int prevVal = verticalScrollBar()->value();
    const int prevMax = verticalScrollBar()->maximum();
    const bool wasAtBottom = (prevMax <= 0) || (prevVal >= prevMax);

    m_programmaticScroll = true;
    verticalScrollBar()->setRange(0, sb);
    verticalScrollBar()->setPageStep(m_screen.rows());
    if (stickBottom || wasAtBottom)
    {
        verticalScrollBar()->setValue(sb);
    }
    m_programmaticScroll = false;
}

void Vt100TerminalWidget::feedData(const QByteArray &data)
{
    if (data.isEmpty())
    {
        return;
    }
    m_screen.feed(data);
    m_cursorBlinkOn = true;
    updateScrollBar(true);
    viewport()->update();
}

void Vt100TerminalWidget::clearScreen()
{
    m_screen.clearAll();
    m_selAnchor = GridPos{};
    m_selCursor = GridPos{};
    updateScrollBar(true);
    viewport()->update();
}

void Vt100TerminalWidget::resetTerminal()
{
    m_screen.reset();
    recalcGridSize();
    m_selAnchor = GridPos{};
    m_selCursor = GridPos{};
    viewport()->update();
}

QColor Vt100TerminalWidget::resolveColor(const Vt100Screen::CellColor &color, bool isFg,
                                         bool boldOrBright) const
{
    const ThemePalette &pal = ThemeManager::instance().palette();
    const bool dark = (pal.mode == ThemeMode::Dark);
    if (color.kind == Vt100Screen::ColorKind::Default)
    {
        return isFg ? pal.terminalFg : pal.terminalBg;
    }
    if (color.kind == Vt100Screen::ColorKind::Rgb)
    {
        return QColor(color.r, color.g, color.b);
    }
    uint8_t idx = color.index;
    if (isFg && boldOrBright && idx < 8)
    {
        idx = static_cast<uint8_t>(idx + 8);
    }
    return xterm256Color(idx, dark);
}

bool Vt100TerminalWidget::event(QEvent *e)
{
    if (e && e->type() == QEvent::KeyPress)
    {
        auto *ke = static_cast<QKeyEvent *>(e);
        if (ke->key() == Qt::Key_Tab || ke->key() == Qt::Key_Backtab)
        {
            keyPressEvent(ke);
            return true;
        }
    }
    return QAbstractScrollArea::event(e);
}

void Vt100TerminalWidget::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event)

    const ThemePalette &pal = ThemeManager::instance().palette();
    QPainter painter(viewport());
    painter.fillRect(viewport()->rect(), pal.terminalBg);

    const int firstTotalRow = verticalScrollBar()->value();
    const int rowsToDraw = m_screen.rows();
    const int colsToDraw = m_screen.cols();
    const int sb = m_screen.scrollbackSize();

    GridPos selStart;
    GridPos selEnd;
    const bool selectionActive = hasSelection();
    if (selectionActive)
    {
        normalizedSelection(selStart, selEnd);
    }

    QColor selBg = pal.accent;
    selBg.setAlpha(pal.mode == ThemeMode::Dark ? 110 : 65);

    QFont normalFont = m_font;
    QFont boldFont = m_font;
    boldFont.setBold(true);

    for (int visR = 0; visR < rowsToDraw; ++visR)
    {
        const int totalRow = firstTotalRow + visR;
        if (totalRow >= m_screen.totalDisplayRows())
        {
            break;
        }
        const auto &row = m_screen.displayRow(totalRow);
        const int y = m_marginY + visR * m_cellHeight;

        for (int c = 0; c < colsToDraw && c < row.size(); ++c)
        {
            const auto &cell = row.at(c);
            if (cell.width == 0)
            {
                continue;
            }
            const int cellSpan = qMax<int>(1, cell.width);
            const int x = m_marginX + c * m_cellWidth;
            const int w = cellSpan * m_cellWidth;

            QColor fg = resolveColor(cell.fg, true, cell.bold);
            QColor bg = resolveColor(cell.bg, false, false);
            if (cell.inverse)
            {
                std::swap(fg, bg);
            }
            if (cell.dim)
            {
                fg.setAlpha(170);
            }

            if (bg != pal.terminalBg)
            {
                painter.fillRect(QRect(x, y, w, m_cellHeight), bg);
            }

            if (selectionActive && totalRow >= selStart.totalRow && totalRow <= selEnd.totalRow)
            {
                const int cBeg = (totalRow == selStart.totalRow) ? selStart.col : 0;
                const int cEnd = (totalRow == selEnd.totalRow) ? selEnd.col : colsToDraw - 1;
                if (c >= cBeg && c <= cEnd)
                {
                    painter.fillRect(QRect(x, y, w, m_cellHeight), selBg);
                }
            }

            if (cell.ch != U' ' && cell.ch != 0)
            {
                QFont f = cell.bold ? boldFont : normalFont;
                f.setItalic(cell.italic);
                painter.setFont(f);
                painter.setPen(fg);
                const QString glyph = QString::fromUcs4(&cell.ch, 1);
                painter.drawText(x, y + m_ascent, glyph);
            }

            if (cell.underline)
            {
                painter.setPen(fg);
                painter.drawLine(x, y + m_cellHeight - 2, x + w - 1, y + m_cellHeight - 2);
            }
        }
    }

    // Cursor rendering
    const int cursorTotalRow = sb + m_screen.cursorRow();
    const int cursorVisRow = cursorTotalRow - firstTotalRow;
    if (m_screen.cursorVisible() && cursorVisRow >= 0 && cursorVisRow < rowsToDraw)
    {
        const int cx = m_marginX + m_screen.cursorCol() * m_cellWidth;
        const int cy = m_marginY + cursorVisRow * m_cellHeight;
        const QRect cursorRect(cx, cy, m_cellWidth, m_cellHeight);
        if (!hasFocus())
        {
            painter.setPen(pal.accent);
            painter.drawRect(cursorRect.adjusted(0, 0, -1, -1));
        }
        else if (m_cursorBlinkOn)
        {
            QColor block = pal.accent;
            block.setAlpha(185);
            painter.fillRect(cursorRect, block);

            const auto &row = m_screen.displayRow(cursorTotalRow);
            if (m_screen.cursorCol() < row.size())
            {
                const auto &cell = row.at(m_screen.cursorCol());
                if (cell.ch != U' ' && cell.ch != 0)
                {
                    painter.setFont(m_font);
                    painter.setPen(Qt::white);
                    painter.drawText(cx, cy + m_ascent, QString::fromUcs4(&cell.ch, 1));
                }
            }
        }
    }
}

void Vt100TerminalWidget::resizeEvent(QResizeEvent *event)
{
    QAbstractScrollArea::resizeEvent(event);
    recalcGridSize();
}

void Vt100TerminalWidget::emitInputBytes(const QByteArray &bytes)
{
    if (bytes.isEmpty())
    {
        return;
    }
    if (m_localEcho)
    {
        feedData(bytes);
    }
    emit rawInputGenerated(bytes);
}

void Vt100TerminalWidget::keyPressEvent(QKeyEvent *event)
{
    const Qt::KeyboardModifiers mods = event->modifiers();
    const int key = event->key();
    const bool ctrl = mods.testFlag(Qt::ControlModifier);
    const bool shift = mods.testFlag(Qt::ShiftModifier);
    const bool alt = mods.testFlag(Qt::AltModifier);

    if (ctrl && shift && key == Qt::Key_C)
    {
        copySelection();
        event->accept();
        return;
    }
    if (ctrl && key == Qt::Key_C && hasSelection())
    {
        copySelection();
        event->accept();
        return;
    }
    if ((ctrl && shift && key == Qt::Key_V) || (shift && key == Qt::Key_Insert))
    {
        pasteClipboard();
        event->accept();
        return;
    }

    QByteArray out;
    const bool appKeys = m_screen.appCursorKeys();

    switch (key)
    {
    case Qt::Key_Return:
    case Qt::Key_Enter:
        out = QByteArrayLiteral("\r");
        break;
    case Qt::Key_Backspace:
        out = QByteArrayLiteral("\x7F");
        break;
    case Qt::Key_Tab:
        out = QByteArrayLiteral("\t");
        break;
    case Qt::Key_Backtab:
        out = QByteArrayLiteral("\x1b[Z");
        break;
    case Qt::Key_Escape:
        out = QByteArrayLiteral("\x1B");
        break;
    case Qt::Key_Up:
        out = appKeys ? QByteArrayLiteral("\x1bOA") : QByteArrayLiteral("\x1b[A");
        break;
    case Qt::Key_Down:
        out = appKeys ? QByteArrayLiteral("\x1bOB") : QByteArrayLiteral("\x1b[B");
        break;
    case Qt::Key_Right:
        out = appKeys ? QByteArrayLiteral("\x1bOC") : QByteArrayLiteral("\x1b[C");
        break;
    case Qt::Key_Left:
        out = appKeys ? QByteArrayLiteral("\x1bOD") : QByteArrayLiteral("\x1b[D");
        break;
    case Qt::Key_Home:
        out = appKeys ? QByteArrayLiteral("\x1bOH") : QByteArrayLiteral("\x1b[H");
        break;
    case Qt::Key_End:
        out = appKeys ? QByteArrayLiteral("\x1bOF") : QByteArrayLiteral("\x1b[F");
        break;
    case Qt::Key_Insert:
        out = QByteArrayLiteral("\x1b[2~");
        break;
    case Qt::Key_Delete:
        out = QByteArrayLiteral("\x1b[3~");
        break;
    case Qt::Key_PageUp:
        out = QByteArrayLiteral("\x1b[5~");
        break;
    case Qt::Key_PageDown:
        out = QByteArrayLiteral("\x1b[6~");
        break;
    case Qt::Key_F1:
        out = QByteArrayLiteral("\x1bOP");
        break;
    case Qt::Key_F2:
        out = QByteArrayLiteral("\x1bOQ");
        break;
    case Qt::Key_F3:
        out = QByteArrayLiteral("\x1bOR");
        break;
    case Qt::Key_F4:
        out = QByteArrayLiteral("\x1bOS");
        break;
    case Qt::Key_F5:
        out = QByteArrayLiteral("\x1b[15~");
        break;
    case Qt::Key_F6:
        out = QByteArrayLiteral("\x1b[17~");
        break;
    case Qt::Key_F7:
        out = QByteArrayLiteral("\x1b[18~");
        break;
    case Qt::Key_F8:
        out = QByteArrayLiteral("\x1b[19~");
        break;
    case Qt::Key_F9:
        out = QByteArrayLiteral("\x1b[20~");
        break;
    case Qt::Key_F10:
        out = QByteArrayLiteral("\x1b[21~");
        break;
    case Qt::Key_F11:
        out = QByteArrayLiteral("\x1b[23~");
        break;
    case Qt::Key_F12:
        out = QByteArrayLiteral("\x1b[24~");
        break;
    default:
        if (ctrl && !alt && key >= Qt::Key_A && key <= Qt::Key_Z)
        {
            out.append(static_cast<char>(key - Qt::Key_A + 1));
        }
        else if (!event->text().isEmpty())
        {
            if (alt)
            {
                out.append('\x1B');
            }
            out.append(event->text().toUtf8());
        }
        break;
    }

    if (!out.isEmpty())
    {
        m_selAnchor = GridPos{};
        m_selCursor = GridPos{};
        emitInputBytes(out);
        event->accept();
        return;
    }
    QAbstractScrollArea::keyPressEvent(event);
}

void Vt100TerminalWidget::inputMethodEvent(QInputMethodEvent *event)
{
    if (event && !event->commitString().isEmpty())
    {
        emitInputBytes(event->commitString().toUtf8());
        event->accept();
        return;
    }
    QAbstractScrollArea::inputMethodEvent(event);
}

QVariant Vt100TerminalWidget::inputMethodQuery(Qt::InputMethodQuery query) const
{
    if (query == Qt::ImCursorRectangle)
    {
        const int visRow = m_screen.scrollbackSize() + m_screen.cursorRow() -
                           verticalScrollBar()->value();
        const int cx = m_marginX + m_screen.cursorCol() * m_cellWidth;
        const int cy = m_marginY + qMax(0, visRow) * m_cellHeight;
        return QRect(cx, cy, m_cellWidth, m_cellHeight);
    }
    return QAbstractScrollArea::inputMethodQuery(query);
}

void Vt100TerminalWidget::focusInEvent(QFocusEvent *event)
{
    m_cursorBlinkOn = true;
    viewport()->update();
    QAbstractScrollArea::focusInEvent(event);
}

void Vt100TerminalWidget::focusOutEvent(QFocusEvent *event)
{
    viewport()->update();
    QAbstractScrollArea::focusOutEvent(event);
}

Vt100TerminalWidget::GridPos Vt100TerminalWidget::hitTest(const QPoint &viewportPos) const
{
    const int maxRow = qMax(0, m_screen.totalDisplayRows() - 1);
    const int visRow = qMax(0, (viewportPos.y() - m_marginY) / m_cellHeight);
    const int totalRow = qBound(0, verticalScrollBar()->value() + visRow, maxRow);
    const int col = qBound(0, (viewportPos.x() - m_marginX) / m_cellWidth, m_screen.cols() - 1);
    return {totalRow, col};
}

bool Vt100TerminalWidget::hasSelection() const
{
    return m_selAnchor.isValid() && m_selCursor.isValid() && !(m_selAnchor == m_selCursor);
}

void Vt100TerminalWidget::normalizedSelection(GridPos &startOut, GridPos &endOut) const
{
    if (m_selCursor < m_selAnchor)
    {
        startOut = m_selCursor;
        endOut = m_selAnchor;
    }
    else
    {
        startOut = m_selAnchor;
        endOut = m_selCursor;
    }
}

void Vt100TerminalWidget::mousePressEvent(QMouseEvent *event)
{
    setFocus(Qt::MouseFocusReason);
    if (event->button() == Qt::LeftButton)
    {
        m_selecting = true;
        m_selAnchor = hitTest(event->pos());
        m_selCursor = m_selAnchor;
        viewport()->update();
    }
    QAbstractScrollArea::mousePressEvent(event);
}

void Vt100TerminalWidget::mouseMoveEvent(QMouseEvent *event)
{
    if (m_selecting)
    {
        m_selCursor = hitTest(event->pos());
        viewport()->update();
    }
    QAbstractScrollArea::mouseMoveEvent(event);
}

void Vt100TerminalWidget::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton)
    {
        m_selecting = false;
    }
    QAbstractScrollArea::mouseReleaseEvent(event);
}

void Vt100TerminalWidget::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton)
    {
        return;
    }
    const GridPos pos = hitTest(event->pos());
    if (!pos.isValid())
    {
        return;
    }
    const auto &row = m_screen.displayRow(pos.totalRow);
    if (row.isEmpty())
    {
        return;
    }
    int c0 = qBound(0, pos.col, row.size() - 1);
    int c1 = c0;
    auto isWord = [&](int c) -> bool {
        const char32_t ch = row.at(c).ch;
        return (ch >= U'0' && ch <= U'9') || (ch >= U'a' && ch <= U'z') ||
               (ch >= U'A' && ch <= U'Z') || ch == U'_' || ch > 0x7FU;
    };
    if (isWord(c0))
    {
        while (c0 > 0 && isWord(c0 - 1))
        {
            --c0;
        }
        while (c1 + 1 < row.size() && isWord(c1 + 1))
        {
            ++c1;
        }
    }
    m_selAnchor = {pos.totalRow, c0};
    m_selCursor = {pos.totalRow, c1};
    viewport()->update();
}

void Vt100TerminalWidget::copySelection()
{
    if (!hasSelection())
    {
        return;
    }
    GridPos s;
    GridPos e;
    normalizedSelection(s, e);
    const QString text = m_screen.extractText(s.totalRow, s.col, e.totalRow, e.col);
    if (auto *cb = QApplication::clipboard())
    {
        cb->setText(text);
    }
}

void Vt100TerminalWidget::pasteClipboard()
{
    if (const auto *cb = QApplication::clipboard())
    {
        QString text = cb->text();
        if (text.isEmpty())
        {
            return;
        }
        text.replace(QStringLiteral("\r\n"), QStringLiteral("\r"));
        text.replace(QLatin1Char('\n'), QLatin1Char('\r'));
        emitInputBytes(text.toUtf8());
    }
}

void Vt100TerminalWidget::contextMenuEvent(QContextMenuEvent *event)
{
    QMenu menu(this);
    QAction *copyAct = menu.addAction(tr("Copy"));
    copyAct->setEnabled(hasSelection());
    QAction *pasteAct = menu.addAction(tr("Paste"));
    menu.addSeparator();
    QAction *clearAct = menu.addAction(tr("Clear Terminal"));
    QAction *resetAct = menu.addAction(tr("Reset VT100"));

    connect(copyAct, &QAction::triggered, this, &Vt100TerminalWidget::copySelection);
    connect(pasteAct, &QAction::triggered, this, &Vt100TerminalWidget::pasteClipboard);
    connect(clearAct, &QAction::triggered, this, &Vt100TerminalWidget::clearScreen);
    connect(resetAct, &QAction::triggered, this, &Vt100TerminalWidget::resetTerminal);

    menu.exec(event->globalPos());
}

} // namespace CherryLink
