#include "modules/serial/PrintfLogView.h"

#include "app/ThemeManager.h"
#include "modules/serial/SerialLogBuffer.h"

#include <QApplication>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QFontDatabase>
#include <QFontMetrics>
#include <QKeyEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QResizeEvent>
#include <QScrollBar>
#include <QWheelEvent>

namespace CherryLink
{
namespace
{
QFont pickMonospaceFont()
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
} // namespace

PrintfLogView::PrintfLogView(SerialLogBuffer *buffer, QWidget *parent)
    : QAbstractScrollArea(parent)
    , m_buffer(buffer)
{
    setFrameShape(QFrame::NoFrame);
    setFocusPolicy(Qt::StrongFocus);
    viewport()->setCursor(Qt::IBeamCursor);
    viewport()->setAutoFillBackground(false);

    updateFontMetrics();

    connect(verticalScrollBar(), &QScrollBar::valueChanged, this, [this](int val) {
        if (m_programmaticScroll)
        {
            return;
        }
        const int maxVal = verticalScrollBar()->maximum();
        const bool atBottom = (maxVal <= 0) || (val >= maxVal);
        if (m_autoScroll != atBottom)
        {
            m_autoScroll = atBottom;
            emit autoScrollChanged(m_autoScroll);
        }
    });

    connect(&ThemeManager::instance(), &ThemeManager::themeChanged, this, [this]() {
        viewport()->update();
    });
}

void PrintfLogView::updateFontMetrics()
{
    m_monoFont = pickMonospaceFont();
    const QFontMetrics fm(m_monoFont);
    m_lineHeight = qMax(16, fm.height() + 4);
    m_ascent = fm.ascent() + 2;
    m_charWidth = qMax(6, fm.horizontalAdvance(QLatin1Char('M')));
    verticalScrollBar()->setSingleStep(1);
    horizontalScrollBar()->setSingleStep(m_charWidth * 4);
}

void PrintfLogView::setShowTimestamp(bool show)
{
    if (m_showTimestamp == show)
    {
        return;
    }
    m_showTimestamp = show;
    m_maxPixelWidth = 0;
    updateScrollBars();
    viewport()->update();
}

void PrintfLogView::setAutoScroll(bool enabled)
{
    if (m_autoScroll == enabled)
    {
        return;
    }
    m_autoScroll = enabled;
    if (m_autoScroll)
    {
        m_programmaticScroll = true;
        verticalScrollBar()->setValue(verticalScrollBar()->maximum());
        m_programmaticScroll = false;
    }
    viewport()->update();
}

void PrintfLogView::resetView()
{
    m_selAnchor = DocPos{};
    m_selCursor = DocPos{};
    m_maxPixelWidth = 0;
    updateScrollBars();
    viewport()->update();
}

void PrintfLogView::notifyBufferUpdated()
{
    updateScrollBars();
    if (m_autoScroll)
    {
        m_programmaticScroll = true;
        verticalScrollBar()->setValue(verticalScrollBar()->maximum());
        m_programmaticScroll = false;
    }
    viewport()->update();
}

void PrintfLogView::updateScrollBars()
{
    const int totalRows = m_buffer ? m_buffer->visibleLineCount() : 0;
    const int visibleRows = qMax(1, viewport()->height() / m_lineHeight);
    const int vMax = qMax(0, totalRows - visibleRows);

    m_programmaticScroll = true;
    verticalScrollBar()->setRange(0, vMax);
    verticalScrollBar()->setPageStep(visibleRows);
    m_programmaticScroll = false;

    const int firstVisible = verticalScrollBar()->value();
    const int lastVisible = qMin(totalRows - 1, firstVisible + visibleRows + 1);
    const QFontMetrics fm(m_monoFont);
    for (int r = firstVisible; r <= lastVisible; ++r)
    {
        const QString txt = renderedRowText(r);
        m_maxPixelWidth = qMax(m_maxPixelWidth, fm.horizontalAdvance(txt) + m_leftPad * 2);
    }

    const int hMax = qMax(0, m_maxPixelWidth - viewport()->width());
    horizontalScrollBar()->setRange(0, hMax);
    horizontalScrollBar()->setPageStep(viewport()->width());
}

QString PrintfLogView::renderedRowText(int visibleRow, int *tsPrefixLenOut) const
{
    if (!m_buffer)
    {
        if (tsPrefixLenOut)
        {
            *tsPrefixLenOut = 0;
        }
        return QString();
    }
    const auto &line = m_buffer->visibleLineAt(visibleRow);
    const QString dirTag = (line.direction == SerialLogBuffer::LogDirection::Tx)
                               ? QStringLiteral("TX > ")
                               : QStringLiteral("RX < ");
    if (m_showTimestamp)
    {
        const QString ts = m_buffer->formatTimestamp(line.timestampMs);
        if (tsPrefixLenOut)
        {
            *tsPrefixLenOut = static_cast<int>(ts.size());
        }
        return ts + dirTag + line.text;
    }
    if (tsPrefixLenOut)
    {
        *tsPrefixLenOut = 0;
    }
    return dirTag + line.text;
}

QColor PrintfLogView::ansiColor(int8_t idx) const
{
    const bool dark = (ThemeManager::instance().currentTheme() == ThemeMode::Dark);
    static const QColor kDarkPalette[16] = {
        QColor(0x47, 0x55, 0x69), QColor(0xF8, 0x71, 0x71), QColor(0x4A, 0xDE, 0x80),
        QColor(0xFA, 0xCC, 0x15), QColor(0x60, 0xA5, 0xFA), QColor(0xC0, 0x84, 0xFC),
        QColor(0x22, 0xD3, 0xEE), QColor(0xE2, 0xE8, 0xF0), QColor(0x64, 0x74, 0x8B),
        QColor(0xFC, 0xA5, 0xA5), QColor(0x86, 0xEF, 0xAC), QColor(0xFD, 0xE0, 0x47),
        QColor(0x93, 0xC5, 0xFD), QColor(0xD8, 0xB4, 0xFE), QColor(0x67, 0xE8, 0xF9),
        QColor(0xFF, 0xFF, 0xFF)};
    static const QColor kLightPalette[16] = {
        QColor(0x33, 0x41, 0x55), QColor(0xDC, 0x26, 0x26), QColor(0x16, 0xA3, 0x4A),
        QColor(0xCA, 0x8A, 0x04), QColor(0x25, 0x63, 0xEB), QColor(0x93, 0x33, 0xEA),
        QColor(0x08, 0x91, 0xB2), QColor(0x47, 0x55, 0x69), QColor(0x64, 0x74, 0x8B),
        QColor(0xEF, 0x44, 0x44), QColor(0x22, 0xC5, 0x5E), QColor(0xD9, 0x77, 0x06),
        QColor(0x3B, 0x82, 0xF6), QColor(0xA8, 0x55, 0xF7), QColor(0x06, 0xB6, 0xD4),
        QColor(0x0F, 0x17, 0x2A)};

    if (idx < 0 || idx >= 16)
    {
        return ThemeManager::instance().palette().terminalFg;
    }
    return dark ? kDarkPalette[idx] : kLightPalette[idx];
}

void PrintfLogView::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event)

    const ThemePalette &pal = ThemeManager::instance().palette();
    QPainter painter(viewport());
    painter.fillRect(viewport()->rect(), pal.terminalBg);
    painter.setFont(m_monoFont);

    if (!m_buffer || m_buffer->visibleLineCount() == 0)
    {
        painter.setPen(pal.textMuted);
        painter.drawText(viewport()->rect(),
                         Qt::AlignCenter,
                         tr("Waiting for serial data..."));
        return;
    }

    const QFontMetrics fm(m_monoFont);
    const int totalRows = m_buffer->visibleLineCount();
    const int firstRow = verticalScrollBar()->value();
    const int visibleRows = (viewport()->height() / m_lineHeight) + 2;
    const int lastRow = qMin(totalRows - 1, firstRow + visibleRows);
    const int xScroll = horizontalScrollBar()->value();

    DocPos selStart;
    DocPos selEnd;
    const bool selectionActive = hasSelection();
    if (selectionActive)
    {
        normalizedSelection(selStart, selEnd);
    }

    QColor selBg = pal.accent;
    selBg.setAlpha(pal.mode == ThemeMode::Dark ? 95 : 55);

    QFont boldFont = m_monoFont;
    boldFont.setBold(true);

    for (int r = firstRow; r <= lastRow; ++r)
    {
        const int yTop = (r - firstRow) * m_lineHeight;
        const int baseLineY = yTop + m_ascent;

        int tsPrefixLen = 0;
        const QString fullText = renderedRowText(r, &tsPrefixLen);
        const auto &line = m_buffer->visibleLineAt(r);
        const bool isTx = (line.direction == SerialLogBuffer::LogDirection::Tx);

        if (isTx)
        {
            const QColor txRowBg = (pal.mode == ThemeMode::Dark) ? QColor(0x13, 0x22, 0x38)
                                                                 : QColor(0xEE, 0xF5, 0xFF);
            painter.fillRect(QRect(0, yTop, viewport()->width(), m_lineHeight), txRowBg);
        }

        if (selectionActive && r >= selStart.row && r <= selEnd.row)
        {
            const int c0 = (r == selStart.row) ? qBound(0, selStart.col, fullText.size()) : 0;
            const int c1 = (r == selEnd.row) ? qBound(0, selEnd.col, fullText.size())
                                             : fullText.size();
            if (c1 > c0 || (r > selStart.row && r < selEnd.row))
            {
                const int x0 = m_leftPad - xScroll + fm.horizontalAdvance(fullText.left(c0));
                const int w = (c1 > c0)
                                  ? fm.horizontalAdvance(fullText.mid(c0, c1 - c0))
                                  : m_charWidth;
                painter.fillRect(QRect(x0, yTop, qMax(4, w), m_lineHeight), selBg);
            }
        }

        int xPos = m_leftPad - xScroll;
        if (tsPrefixLen > 0)
        {
            const QString tsStr = fullText.left(tsPrefixLen);
            painter.setFont(m_monoFont);
            painter.setPen(pal.textMuted);
            painter.drawText(xPos, baseLineY, tsStr);
            xPos += fm.horizontalAdvance(tsStr);
        }

        const QString dirStr = fullText.mid(tsPrefixLen, 5);
        painter.setFont(boldFont);
        painter.setPen(isTx ? pal.accent : pal.success);
        painter.drawText(xPos, baseLineY, dirStr);
        xPos += QFontMetrics(boldFont).horizontalAdvance(dirStr);

        if (isTx)
        {
            painter.setFont(m_monoFont);
            painter.setPen(pal.mode == ThemeMode::Dark ? QColor(0x93, 0xC5, 0xFD)
                                                       : QColor(0x1D, 0x4E, 0xD8));
            painter.drawText(xPos, baseLineY, line.text);
        }
        else if (line.spans.isEmpty())
        {
            painter.setFont(m_monoFont);
            painter.setPen(pal.terminalFg);
            painter.drawText(xPos, baseLineY, line.text);
        }
        else
        {
            for (const auto &span : line.spans)
            {
                if (span.start >= line.text.size() || span.length <= 0)
                {
                    continue;
                }
                const QString seg = line.text.mid(span.start, span.length);
                painter.setFont(span.bold ? boldFont : m_monoFont);
                painter.setPen(span.fgIndex >= 0 ? ansiColor(span.fgIndex) : pal.terminalFg);
                painter.drawText(xPos, baseLineY, seg);
                xPos += QFontMetrics(span.bold ? boldFont : m_monoFont).horizontalAdvance(seg);
            }
        }
    }
}

void PrintfLogView::resizeEvent(QResizeEvent *event)
{
    QAbstractScrollArea::resizeEvent(event);
    updateScrollBars();
    if (m_autoScroll)
    {
        m_programmaticScroll = true;
        verticalScrollBar()->setValue(verticalScrollBar()->maximum());
        m_programmaticScroll = false;
    }
}

PrintfLogView::DocPos PrintfLogView::hitTest(const QPoint &viewportPos) const
{
    if (!m_buffer || m_buffer->visibleLineCount() == 0)
    {
        return DocPos{};
    }
    const int totalRows = m_buffer->visibleLineCount();
    const int firstRow = verticalScrollBar()->value();
    const int row = qBound(0, firstRow + (viewportPos.y() / m_lineHeight), totalRows - 1);
    const QString text = renderedRowText(row);
    const int targetX = viewportPos.x() + horizontalScrollBar()->value() - m_leftPad;
    if (targetX <= 0)
    {
        return {row, 0};
    }

    const QFontMetrics fm(m_monoFont);
    int bestCol = text.size();
    int prevWidth = 0;
    for (int c = 1; c <= text.size(); ++c)
    {
        const int w = fm.horizontalAdvance(text.left(c));
        if (targetX < (prevWidth + w) / 2)
        {
            bestCol = c - 1;
            break;
        }
        prevWidth = w;
    }
    return {row, bestCol};
}

bool PrintfLogView::hasSelection() const
{
    return m_selAnchor.isValid() && m_selCursor.isValid() && !(m_selAnchor == m_selCursor);
}

void PrintfLogView::normalizedSelection(DocPos &startOut, DocPos &endOut) const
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

void PrintfLogView::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton)
    {
        m_selecting = true;
        m_selAnchor = hitTest(event->pos());
        m_selCursor = m_selAnchor;
        viewport()->update();
    }
    QAbstractScrollArea::mousePressEvent(event);
}

void PrintfLogView::mouseMoveEvent(QMouseEvent *event)
{
    if (m_selecting)
    {
        m_selCursor = hitTest(event->pos());
        viewport()->update();
    }
    QAbstractScrollArea::mouseMoveEvent(event);
}

void PrintfLogView::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton)
    {
        m_selecting = false;
    }
    QAbstractScrollArea::mouseReleaseEvent(event);
}

void PrintfLogView::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton)
    {
        return;
    }
    const DocPos pos = hitTest(event->pos());
    if (!pos.isValid())
    {
        return;
    }
    const QString text = renderedRowText(pos.row);
    if (text.isEmpty())
    {
        return;
    }
    int c0 = qBound(0, pos.col, text.size() - 1);
    int c1 = c0;
    auto isWordChar = [](QChar ch) { return ch.isLetterOrNumber() || ch == QLatin1Char('_'); };
    if (isWordChar(text.at(c0)))
    {
        while (c0 > 0 && isWordChar(text.at(c0 - 1)))
        {
            --c0;
        }
        while (c1 < text.size() && isWordChar(text.at(c1)))
        {
            ++c1;
        }
    }
    else
    {
        c1 = qMin(text.size(), c0 + 1);
    }
    m_selAnchor = {pos.row, c0};
    m_selCursor = {pos.row, c1};
    viewport()->update();
}

void PrintfLogView::keyPressEvent(QKeyEvent *event)
{
    if (event->matches(QKeySequence::Copy))
    {
        copySelection();
        event->accept();
        return;
    }
    if (event->matches(QKeySequence::SelectAll))
    {
        selectAllLines();
        event->accept();
        return;
    }
    QAbstractScrollArea::keyPressEvent(event);
}

void PrintfLogView::wheelEvent(QWheelEvent *event)
{
    QAbstractScrollArea::wheelEvent(event);
}

void PrintfLogView::copySelection()
{
    if (!m_buffer || !hasSelection())
    {
        return;
    }
    DocPos s;
    DocPos e;
    normalizedSelection(s, e);

    QStringList rows;
    for (int r = s.row; r <= e.row; ++r)
    {
        const QString line = renderedRowText(r);
        const int c0 = (r == s.row) ? qBound(0, s.col, line.size()) : 0;
        const int c1 = (r == e.row) ? qBound(0, e.col, line.size()) : line.size();
        rows.push_back(line.mid(c0, qMax(0, c1 - c0)));
    }
    if (auto *cb = QApplication::clipboard())
    {
        cb->setText(rows.join(QLatin1Char('\n')));
    }
}

void PrintfLogView::selectAllLines()
{
    if (!m_buffer || m_buffer->visibleLineCount() == 0)
    {
        return;
    }
    const int lastRow = m_buffer->visibleLineCount() - 1;
    m_selAnchor = {0, 0};
    m_selCursor = {lastRow, static_cast<int>(renderedRowText(lastRow).size())};
    viewport()->update();
}

void PrintfLogView::contextMenuEvent(QContextMenuEvent *event)
{
    QMenu menu(this);
    QAction *copyAct = menu.addAction(tr("Copy"));
    copyAct->setEnabled(hasSelection());
    QAction *selectAllAct = menu.addAction(tr("Select All"));
    selectAllAct->setEnabled(m_buffer && m_buffer->visibleLineCount() > 0);
    menu.addSeparator();
    QAction *clearAct = menu.addAction(tr("Clear"));

    connect(copyAct, &QAction::triggered, this, &PrintfLogView::copySelection);
    connect(selectAllAct, &QAction::triggered, this, &PrintfLogView::selectAllLines);
    connect(clearAct, &QAction::triggered, this, &PrintfLogView::clearRequested);

    menu.exec(event->globalPos());
}

void PrintfLogView::changeEvent(QEvent *event)
{
    if (event && event->type() == QEvent::FontChange)
    {
        updateFontMetrics();
        viewport()->update();
    }
    QAbstractScrollArea::changeEvent(event);
}

} // namespace CherryLink
