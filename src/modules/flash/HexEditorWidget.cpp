#include "modules/flash/HexEditorWidget.h"

#include "app/ThemeManager.h"
#include "modules/flash/HexDocument.h"

#include <QApplication>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QDragEnterEvent>
#include <QDragLeaveEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QFileInfo>
#include <QFontDatabase>
#include <QFontMetrics>
#include <QKeyEvent>
#include <QMenu>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPen>
#include <QResizeEvent>
#include <QScrollBar>
#include <QUrl>
#include <algorithm>

namespace CherryLink
{
namespace
{

QFont pickHexFont()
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

QString extractDroppedLocalFile(const QMimeData *mime)
{
    if (!mime || !mime->hasUrls())
    {
        return QString();
    }
    const QList<QUrl> urls = mime->urls();
    for (const QUrl &url : urls)
    {
        if (url.isLocalFile())
        {
            const QString local = url.toLocalFile();
            if (QFileInfo(local).isFile())
            {
                return local;
            }
        }
    }
    return QString();
}

} // namespace

HexEditorWidget::HexEditorWidget(HexDocument *doc, QWidget *parent)
    : QAbstractScrollArea(parent)
    , m_doc(doc)
{
    setFrameShape(QFrame::NoFrame);
    setFocusPolicy(Qt::StrongFocus);
    viewport()->setCursor(Qt::IBeamCursor);
    viewport()->setAutoFillBackground(false);

    updateLayoutMetrics();
    updateScrollBars();

    connect(&ThemeManager::instance(), &ThemeManager::themeChanged, this, [this]() {
        viewport()->update();
    });
}

void HexEditorWidget::updateLayoutMetrics()
{
    m_font = pickHexFont();
    const QFontMetrics fm(m_font);
    m_charW = qMax(7, fm.horizontalAdvance(QLatin1Char('0')));
    m_rowH = qMax(18, fm.height() + 4);
    m_ascent = fm.ascent() + 2;
    m_headerH = m_rowH + 6;
    m_leftPad = 12;
    m_hexX = m_leftPad + 10 * m_charW;
    // 16 bytes * 3 chars + mid-group 1 space + gap to ASCII 2 chars
    m_asciiX = m_hexX + (16 * 3 + 3) * m_charW;
    m_totalPixelW = m_asciiX + 16 * m_charW + m_leftPad;

    verticalScrollBar()->setSingleStep(1);
    horizontalScrollBar()->setSingleStep(m_charW * 4);
}

int HexEditorWidget::totalRows() const
{
    if (!m_doc || m_doc->isEmpty())
    {
        return 0;
    }
    return static_cast<int>((m_doc->size() + 15U) / 16U);
}

int HexEditorWidget::visibleDataRows() const
{
    const int avail = qMax(m_rowH, viewport()->height() - m_headerH);
    return qMax(1, avail / m_rowH);
}

void HexEditorWidget::updateScrollBars()
{
    const int rows = totalRows();
    const int vis = visibleDataRows();
    const int vMax = qMax(0, rows - vis);
    verticalScrollBar()->setRange(0, vMax);
    verticalScrollBar()->setPageStep(vis);

    const int hMax = qMax(0, m_totalPixelW - viewport()->width());
    horizontalScrollBar()->setRange(0, hMax);
    horizontalScrollBar()->setPageStep(viewport()->width());
}

void HexEditorWidget::setReadOnly(bool readOnly)
{
    if (m_readOnly == readOnly)
    {
        return;
    }
    m_readOnly = readOnly;
    m_nibblePos = 0;
    viewport()->update();
}

void HexEditorWidget::setBaseAddress(uint64_t baseAddress)
{
    if (m_baseAddress == baseAddress)
    {
        return;
    }
    m_baseAddress = baseAddress;
    viewport()->update();
}

void HexEditorWidget::setFileDropEnabled(bool enabled)
{
    if (m_fileDropEnabled == enabled)
    {
        return;
    }
    m_fileDropEnabled = enabled;
    setAcceptDrops(enabled);
    viewport()->setAcceptDrops(enabled);
    if (!enabled)
    {
        m_dragHovering = false;
    }
    viewport()->update();
}

void HexEditorWidget::refreshFromDocument()
{
    const uint32_t sz = m_doc ? m_doc->size() : 0U;
    if (sz == 0U)
    {
        m_cursorOffset = 0;
        m_hasSelAnchor = false;
    }
    else
    {
        m_cursorOffset = qMin(m_cursorOffset, sz - 1U);
    }
    m_nibblePos = 0;
    updateScrollBars();
    emitCursorSignal();
    viewport()->update();
}

void HexEditorWidget::gotoOffset(uint32_t offset)
{
    if (!m_doc || m_doc->isEmpty())
    {
        return;
    }
    m_cursorOffset = qMin(offset, m_doc->size() - 1U);
    m_nibblePos = 0;
    m_hasSelAnchor = false;
    ensureCursorVisible();
    emitCursorSignal();
    viewport()->update();
}

void HexEditorWidget::selectRange(uint32_t startOffset, uint32_t length)
{
    if (!m_doc || m_doc->isEmpty() || length == 0U)
    {
        return;
    }
    const uint32_t maxOff = m_doc->size() - 1U;
    const uint32_t s = qMin(startOffset, maxOff);
    const uint32_t e = qMin<uint32_t>(s + length - 1U, maxOff);
    m_selAnchor = s;
    m_selEnd = e;
    m_hasSelAnchor = true;
    m_cursorOffset = s;
    m_nibblePos = 0;
    ensureCursorVisible();
    emitCursorSignal();
    viewport()->update();
}

void HexEditorWidget::ensureCursorVisible()
{
    const int row = static_cast<int>(m_cursorOffset / 16U);
    const int first = verticalScrollBar()->value();
    const int vis = visibleDataRows();
    if (row < first)
    {
        verticalScrollBar()->setValue(row);
    }
    else if (row >= first + vis)
    {
        verticalScrollBar()->setValue(qMax(0, row - vis + 1));
    }
}

void HexEditorWidget::emitCursorSignal()
{
    if (!m_doc || m_doc->isEmpty())
    {
        emit cursorChanged(0U, 0xFFU, false);
        return;
    }
    emit cursorChanged(m_cursorOffset, m_doc->byteAt(m_cursorOffset),
                       m_doc->isModified(m_cursorOffset));
}

int HexEditorWidget::hexByteX(int col) const
{
    const int extraGap = (col >= 8) ? m_charW : 0;
    return m_hexX + col * 3 * m_charW + extraGap;
}

int HexEditorWidget::asciiCharX(int col) const
{
    return m_asciiX + col * m_charW;
}

bool HexEditorWidget::hasSelection() const
{
    return m_hasSelAnchor && m_doc && !m_doc->isEmpty();
}

bool HexEditorWidget::selectionRange(uint32_t &startOut, uint32_t &endOut) const
{
    if (!m_doc || m_doc->isEmpty())
    {
        return false;
    }
    if (hasSelection())
    {
        normalizedSelection(startOut, endOut);
    }
    else
    {
        startOut = m_cursorOffset;
        endOut = m_cursorOffset;
    }
    return true;
}

void HexEditorWidget::normalizedSelection(uint32_t &startOut, uint32_t &endOut) const
{
    startOut = qMin(m_selAnchor, m_selEnd);
    endOut = qMax(m_selAnchor, m_selEnd);
}

bool HexEditorWidget::event(QEvent *e)
{
    if (e && e->type() == QEvent::KeyPress)
    {
        auto *ke = static_cast<QKeyEvent *>(e);
        if (ke->key() == Qt::Key_Tab)
        {
            m_activePane =
                (m_activePane == ActivePane::Hex) ? ActivePane::Ascii : ActivePane::Hex;
            m_nibblePos = 0;
            viewport()->update();
            return true;
        }
    }
    return QAbstractScrollArea::event(e);
}

void HexEditorWidget::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event)

    const ThemePalette &pal = ThemeManager::instance().palette();
    QPainter painter(viewport());
    painter.fillRect(viewport()->rect(), pal.terminalBg);
    painter.setFont(m_font);

    const int xShift = -horizontalScrollBar()->value();

    // 1. Sticky Header bar
    painter.fillRect(QRect(0, 0, viewport()->width(), m_headerH), pal.surfaceAltBg);
    painter.setPen(pal.border);
    painter.drawLine(0, m_headerH - 1, viewport()->width(), m_headerH - 1);

    const int headerBaseline = ((m_headerH - m_rowH) / 2) + m_ascent;
    painter.setPen(pal.textSecondary);
    painter.drawText(m_leftPad + xShift, headerBaseline, QStringLiteral("Offset"));
    for (int col = 0; col < 16; ++col)
    {
        painter.drawText(hexByteX(col) + xShift, headerBaseline,
                         QStringLiteral("%1").arg(col, 2, 16, QLatin1Char('0')).toUpper());
    }
    painter.drawText(m_asciiX + xShift, headerBaseline, QStringLiteral("ASCII"));

    if (!m_readOnly)
    {
        const QString badgeTxt = QStringLiteral("EDIT");
        const int bw = 42;
        const int bx = qMax(m_asciiX + 16 * m_charW + 10 + xShift, viewport()->width() - bw - 10);
        const QRect bRect(bx, 3, bw, m_headerH - 7);
        painter.fillRect(bRect, pal.accent);
        painter.setPen(Qt::white);
        painter.drawText(bRect, Qt::AlignCenter, badgeTxt);
    }

    if (!m_doc || m_doc->isEmpty())
    {
        painter.setPen(pal.textMuted);
        const QString emptyText =
            m_fileDropEnabled ? tr("No flash buffer loaded. Drop a file here to load.")
                              : tr("No flash buffer loaded.");
        painter.drawText(QRect(0, m_headerH, viewport()->width(), viewport()->height() - m_headerH),
                         Qt::AlignCenter, emptyText);
        if (m_dragHovering)
        {
            QColor overlay = pal.accent;
            overlay.setAlpha(pal.mode == ThemeMode::Dark ? 36 : 24);
            const QRect dropRect = viewport()->rect().adjusted(4, 4, -4, -4);
            painter.fillRect(dropRect, overlay);
            QPen pen(pal.accent, 2, Qt::DashLine);
            painter.setPen(pen);
            painter.drawRoundedRect(dropRect, 6, 6);

            const QString hint = tr("Drop file to load");
            const QFontMetrics fm(painter.font());
            const int badgeW = qMax(140, fm.horizontalAdvance(hint) + 32);
            const int badgeH = m_rowH + 10;
            const QRect badgeRect((viewport()->width() - badgeW) / 2,
                                  (viewport()->height() - badgeH) / 2, badgeW, badgeH);
            painter.setPen(Qt::NoPen);
            painter.setBrush(pal.accent);
            painter.drawRoundedRect(badgeRect, 6, 6);
            painter.setPen(Qt::white);
            painter.drawText(badgeRect, Qt::AlignCenter, hint);
        }
        return;
    }

    // 2. Visible rows
    const int firstRow = verticalScrollBar()->value();
    const int rowsToDraw = visibleDataRows() + 1;
    const int maxRow = totalRows();
    const uint32_t docSize = m_doc->size();

    uint32_t selS = 0;
    uint32_t selE = 0;
    const bool selActive = hasSelection();
    if (selActive)
    {
        normalizedSelection(selS, selE);
    }

    QColor selBg = pal.accent;
    selBg.setAlpha(pal.mode == ThemeMode::Dark ? 85 : 50);

    for (int r = 0; r < rowsToDraw && (firstRow + r) < maxRow; ++r)
    {
        const int rowIndex = firstRow + r;
        const int yTop = m_headerH + r * m_rowH;
        const int baselineY = yTop + m_ascent;
        const uint32_t rowOffset = static_cast<uint32_t>(rowIndex) * 16U;

        if ((rowIndex % 2) == 1)
        {
            QColor stripe = pal.surfaceAltBg;
            stripe.setAlpha(pal.mode == ThemeMode::Dark ? 70 : 120);
            painter.fillRect(QRect(0, yTop, viewport()->width(), m_rowH), stripe);
        }

        // Offset column
        painter.setPen(pal.hexOffsetFg);
        painter.drawText(m_leftPad + xShift, baselineY,
                         QStringLiteral("%1").arg(m_baseAddress + rowOffset, 8, 16, QLatin1Char('0')).toUpper());

        // Mid-byte subtle divider at col 8
        const int midLineX = hexByteX(8) - m_charW / 2 + xShift;
        painter.setPen(pal.border);
        painter.drawLine(midLineX, yTop + 2, midLineX, yTop + m_rowH - 2);

        const int colsInRow = static_cast<int>(qMin<uint32_t>(16U, docSize - rowOffset));
        for (int c = 0; c < colsInRow; ++c)
        {
            const uint32_t off = rowOffset + static_cast<uint32_t>(c);
            const uint8_t val = m_doc->byteAt(off);
            const bool modified = m_doc->isModified(off);
            const bool isCursor = (off == m_cursorOffset);
            const bool inSel = selActive && (off >= selS && off <= selE);

            const int hx = hexByteX(c) + xShift;
            const int ax = asciiCharX(c) + xShift;
            const QRect hexRect(hx - 2, yTop + 1, m_charW * 2 + 4, m_rowH - 2);
            const QRect ascRect(ax, yTop + 1, m_charW, m_rowH - 2);

            if (modified)
            {
                painter.fillRect(hexRect, pal.hexModifiedBg);
                painter.fillRect(ascRect, pal.hexModifiedBg);
            }
            if (inSel)
            {
                painter.fillRect(hexRect, selBg);
                painter.fillRect(ascRect, selBg);
            }
            if (isCursor)
            {
                if (m_activePane == ActivePane::Hex)
                {
                    painter.fillRect(hexRect, pal.accent);
                    painter.setPen(pal.accent);
                    painter.drawRect(ascRect.adjusted(0, 0, -1, -1));
                }
                else
                {
                    painter.fillRect(ascRect, pal.accent);
                    painter.setPen(pal.accent);
                    painter.drawRect(hexRect.adjusted(0, 0, -1, -1));
                }
            }

            // Hex byte text
            if (isCursor && m_activePane == ActivePane::Hex)
            {
                painter.setPen(Qt::white);
            }
            else if (modified)
            {
                painter.setPen(pal.hexModifiedFg);
            }
            else if (val == 0xFFU || val == 0x00U)
            {
                painter.setPen(pal.textMuted);
            }
            else
            {
                painter.setPen(pal.terminalFg);
            }
            painter.drawText(hx, baselineY,
                             QStringLiteral("%1").arg(val, 2, 16, QLatin1Char('0')).toUpper());

            // ASCII text
            if (isCursor && m_activePane == ActivePane::Ascii)
            {
                painter.setPen(Qt::white);
            }
            else if (modified)
            {
                painter.setPen(pal.hexModifiedFg);
            }
            else if (val >= 0x20U && val <= 0x7EU)
            {
                painter.setPen(pal.terminalFg);
            }
            else
            {
                painter.setPen(pal.textMuted);
            }
            const QChar asciiCh =
                (val >= 0x20U && val <= 0x7EU) ? QChar::fromLatin1(static_cast<char>(val))
                                               : QLatin1Char('.');
            painter.drawText(ax, baselineY, QString(asciiCh));
        }
    }

    if (m_dragHovering)
    {
        QColor overlay = pal.accent;
        overlay.setAlpha(pal.mode == ThemeMode::Dark ? 36 : 24);
        const QRect dropRect = viewport()->rect().adjusted(4, 4, -4, -4);
        painter.fillRect(dropRect, overlay);
        QPen pen(pal.accent, 2, Qt::DashLine);
        painter.setPen(pen);
        painter.drawRoundedRect(dropRect, 6, 6);

        const QString hint = tr("Drop file to load");
        const QFontMetrics fm(painter.font());
        const int badgeW = qMax(140, fm.horizontalAdvance(hint) + 32);
        const int badgeH = m_rowH + 10;
        const QRect badgeRect((viewport()->width() - badgeW) / 2,
                              (viewport()->height() - badgeH) / 2, badgeW, badgeH);
        painter.setPen(Qt::NoPen);
        painter.setBrush(pal.accent);
        painter.drawRoundedRect(badgeRect, 6, 6);
        painter.setPen(Qt::white);
        painter.drawText(badgeRect, Qt::AlignCenter, hint);
    }
}

void HexEditorWidget::resizeEvent(QResizeEvent *event)
{
    QAbstractScrollArea::resizeEvent(event);
    updateScrollBars();
}

bool HexEditorWidget::hitTest(const QPoint &viewportPos, uint32_t &offsetOut,
                              ActivePane &paneOut) const
{
    if (!m_doc || m_doc->isEmpty())
    {
        return false;
    }
    const int relY = qMax(0, viewportPos.y() - m_headerH);
    const int row = qBound(0, verticalScrollBar()->value() + (relY / m_rowH),
                           qMax(0, totalRows() - 1));
    const int vx = viewportPos.x() + horizontalScrollBar()->value();

    int col = 0;
    if (vx >= m_asciiX - m_charW)
    {
        paneOut = ActivePane::Ascii;
        col = qBound(0, (vx - m_asciiX) / m_charW, 15);
    }
    else
    {
        paneOut = ActivePane::Hex;
        int bestCol = 0;
        int bestDist = 1000000;
        for (int c = 0; c < 16; ++c)
        {
            const int center = hexByteX(c) + m_charW;
            const int dist = qAbs(vx - center);
            if (dist < bestDist)
            {
                bestDist = dist;
                bestCol = c;
            }
        }
        col = bestCol;
    }

    const uint32_t candidate = static_cast<uint32_t>(row) * 16U + static_cast<uint32_t>(col);
    offsetOut = qMin(candidate, m_doc->size() - 1U);
    return true;
}

void HexEditorWidget::mousePressEvent(QMouseEvent *event)
{
    setFocus(Qt::MouseFocusReason);
    if (event->button() == Qt::LeftButton)
    {
        uint32_t off = 0;
        ActivePane pane = ActivePane::Hex;
        if (hitTest(event->pos(), off, pane))
        {
            m_selecting = true;
            m_activePane = pane;
            m_cursorOffset = off;
            m_nibblePos = 0;
            m_selAnchor = off;
            m_selEnd = off;
            m_hasSelAnchor = false;
            emitCursorSignal();
            viewport()->update();
        }
    }
    QAbstractScrollArea::mousePressEvent(event);
}

void HexEditorWidget::mouseMoveEvent(QMouseEvent *event)
{
    if (m_selecting)
    {
        uint32_t off = 0;
        ActivePane pane = m_activePane;
        if (hitTest(event->pos(), off, pane))
        {
            m_selEnd = off;
            m_hasSelAnchor = (m_selEnd != m_selAnchor);
            m_cursorOffset = off;
            m_nibblePos = 0;
            emitCursorSignal();
            viewport()->update();
        }
    }
    QAbstractScrollArea::mouseMoveEvent(event);
}

void HexEditorWidget::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton)
    {
        m_selecting = false;
    }
    QAbstractScrollArea::mouseReleaseEvent(event);
}

void HexEditorWidget::keyPressEvent(QKeyEvent *event)
{
    if (!m_doc || m_doc->isEmpty())
    {
        QAbstractScrollArea::keyPressEvent(event);
        return;
    }

    if (event->matches(QKeySequence::Copy))
    {
        copySelectionHex();
        event->accept();
        return;
    }
    if (!m_readOnly && event->matches(QKeySequence::Undo))
    {
        undoEdit();
        event->accept();
        return;
    }
    if (!m_readOnly && event->matches(QKeySequence::Redo))
    {
        redoEdit();
        event->accept();
        return;
    }

    const uint32_t maxOff = m_doc->size() - 1U;
    const int key = event->key();
    const Qt::KeyboardModifiers mods = event->modifiers();

    if (mods.testFlag(Qt::ControlModifier) && key == Qt::Key_G)
    {
        emit gotoAddressRequested();
        event->accept();
        return;
    }

    bool moved = true;
    switch (key)
    {
    case Qt::Key_Left:
        if (m_cursorOffset > 0U)
        {
            --m_cursorOffset;
        }
        m_nibblePos = 0;
        break;
    case Qt::Key_Right:
        if (m_cursorOffset < maxOff)
        {
            ++m_cursorOffset;
        }
        m_nibblePos = 0;
        break;
    case Qt::Key_Up:
        m_cursorOffset = (m_cursorOffset >= 16U) ? (m_cursorOffset - 16U) : m_cursorOffset;
        m_nibblePos = 0;
        break;
    case Qt::Key_Down:
        m_cursorOffset = qMin(maxOff, m_cursorOffset + 16U);
        m_nibblePos = 0;
        break;
    case Qt::Key_PageUp:
    {
        const uint32_t step = static_cast<uint32_t>(visibleDataRows()) * 16U;
        m_cursorOffset = (m_cursorOffset >= step) ? (m_cursorOffset - step) : 0U;
        m_nibblePos = 0;
        break;
    }
    case Qt::Key_PageDown:
    {
        const uint32_t step = static_cast<uint32_t>(visibleDataRows()) * 16U;
        m_cursorOffset = qMin(maxOff, m_cursorOffset + step);
        m_nibblePos = 0;
        break;
    }
    case Qt::Key_Home:
        m_cursorOffset = mods.testFlag(Qt::ControlModifier) ? 0U : (m_cursorOffset & ~0x0FU);
        m_nibblePos = 0;
        break;
    case Qt::Key_End:
        m_cursorOffset = mods.testFlag(Qt::ControlModifier)
                             ? maxOff
                             : qMin(maxOff, (m_cursorOffset & ~0x0FU) + 15U);
        m_nibblePos = 0;
        break;
    default:
        moved = false;
        break;
    }

    if (moved)
    {
        m_hasSelAnchor = false;
        ensureCursorVisible();
        emitCursorSignal();
        viewport()->update();
        event->accept();
        return;
    }

    // Handle byte editing in active pane only when Edit Mode is enabled (ignore Ctrl/Alt shortcuts)
    if (!m_readOnly && !mods.testFlag(Qt::ControlModifier) && !mods.testFlag(Qt::AltModifier) &&
        !event->text().isEmpty())
    {
        const QChar ch = event->text().at(0);
        const ushort uc = ch.unicode();
        if (m_activePane == ActivePane::Hex)
        {
            int nib = -1;
            if (uc >= '0' && uc <= '9')
            {
                nib = uc - '0';
            }
            else if (uc >= 'a' && uc <= 'f')
            {
                nib = 10 + (uc - 'a');
            }
            else if (uc >= 'A' && uc <= 'F')
            {
                nib = 10 + (uc - 'A');
            }

            if (nib >= 0)
            {
                const uint8_t curVal = m_doc->byteAt(m_cursorOffset);
                const uint8_t newVal =
                    (m_nibblePos == 0)
                        ? static_cast<uint8_t>((nib << 4) | (curVal & 0x0FU))
                        : static_cast<uint8_t>((curVal & 0xF0U) | nib);
                m_doc->setByte(m_cursorOffset, newVal);
                m_hasSelAnchor = false;
                if (m_nibblePos == 0)
                {
                    m_nibblePos = 1;
                }
                else
                {
                    m_nibblePos = 0;
                    if (m_cursorOffset < maxOff)
                    {
                        ++m_cursorOffset;
                    }
                }
                ensureCursorVisible();
                emitCursorSignal();
                emit documentEdited();
                viewport()->update();
                event->accept();
                return;
            }
        }
        else if (uc >= 0x20U && uc <= 0x7EU)
        {
            m_doc->setByte(m_cursorOffset, static_cast<uint8_t>(uc & 0x7FU));
            m_hasSelAnchor = false;
            if (m_cursorOffset < maxOff)
            {
                ++m_cursorOffset;
            }
            ensureCursorVisible();
            emitCursorSignal();
            emit documentEdited();
            viewport()->update();
            event->accept();
            return;
        }
    }

    QAbstractScrollArea::keyPressEvent(event);
}

void HexEditorWidget::copySelectionHex()
{
    if (!m_doc || m_doc->isEmpty())
    {
        return;
    }
    uint32_t s = m_cursorOffset;
    uint32_t e = m_cursorOffset;
    if (hasSelection())
    {
        normalizedSelection(s, e);
    }

    const uint32_t maxCopy = qMin<uint32_t>(e - s + 1U, 65536U);
    QStringList parts;
    parts.reserve(static_cast<int>(maxCopy));
    for (uint32_t i = 0U; i < maxCopy; ++i)
    {
        parts.push_back(QStringLiteral("%1").arg(m_doc->byteAt(s + i), 2, 16, QLatin1Char('0')).toUpper());
    }
    if (auto *cb = QApplication::clipboard())
    {
        cb->setText(parts.join(QLatin1Char(' ')));
    }
}

void HexEditorWidget::copySelectionAscii()
{
    if (!m_doc || m_doc->isEmpty())
    {
        return;
    }
    uint32_t s = m_cursorOffset;
    uint32_t e = m_cursorOffset;
    if (hasSelection())
    {
        normalizedSelection(s, e);
    }

    const uint32_t maxCopy = qMin<uint32_t>(e - s + 1U, 65536U);
    QString out;
    out.reserve(static_cast<int>(maxCopy));
    for (uint32_t i = 0U; i < maxCopy; ++i)
    {
        const uint8_t b = m_doc->byteAt(s + i);
        out.append((b >= 0x20U && b <= 0x7EU) ? QChar::fromLatin1(static_cast<char>(b))
                                              : QLatin1Char('.'));
    }
    if (auto *cb = QApplication::clipboard())
    {
        cb->setText(out);
    }
}

void HexEditorWidget::undoEdit()
{
    if (!m_doc)
    {
        return;
    }
    if (const auto off = m_doc->undo())
    {
        m_cursorOffset = *off;
        m_nibblePos = 0;
        ensureCursorVisible();
        emitCursorSignal();
        emit documentEdited();
        viewport()->update();
    }
}

void HexEditorWidget::redoEdit()
{
    if (!m_doc)
    {
        return;
    }
    if (const auto off = m_doc->redo())
    {
        m_cursorOffset = *off;
        m_nibblePos = 0;
        ensureCursorVisible();
        emitCursorSignal();
        emit documentEdited();
        viewport()->update();
    }
}

void HexEditorWidget::contextMenuEvent(QContextMenuEvent *event)
{
    QMenu menu(this);
    QAction *copyHexAct = menu.addAction(tr("Copy Hex"));
    QAction *copyAscAct = menu.addAction(tr("Copy ASCII"));
    menu.addSeparator();
    QAction *undoAct = menu.addAction(tr("Undo"));
    undoAct->setEnabled(!m_readOnly && m_doc && m_doc->canUndo());
    QAction *redoAct = menu.addAction(tr("Redo"));
    redoAct->setEnabled(!m_readOnly && m_doc && m_doc->canRedo());
    QAction *fillAct = menu.addAction(tr("Fill Selection..."));
    fillAct->setEnabled(!m_readOnly && m_doc && !m_doc->isEmpty());
    menu.addSeparator();
    QAction *gotoAct = menu.addAction(tr("Go to Address..."));

    connect(copyHexAct, &QAction::triggered, this, &HexEditorWidget::copySelectionHex);
    connect(copyAscAct, &QAction::triggered, this, &HexEditorWidget::copySelectionAscii);
    connect(undoAct, &QAction::triggered, this, &HexEditorWidget::undoEdit);
    connect(redoAct, &QAction::triggered, this, &HexEditorWidget::redoEdit);
    connect(fillAct, &QAction::triggered, this, [this]() {
        uint32_t s = 0;
        uint32_t e = 0;
        if (selectionRange(s, e))
        {
            emit fillSelectionRequested(s, e);
        }
    });
    connect(gotoAct, &QAction::triggered, this, &HexEditorWidget::gotoAddressRequested);

    menu.exec(event->globalPos());
}

void HexEditorWidget::dragEnterEvent(QDragEnterEvent *event)
{
    if (m_fileDropEnabled && isEnabled() &&
        !extractDroppedLocalFile(event->mimeData()).isEmpty())
    {
        event->acceptProposedAction();
        if (!m_dragHovering)
        {
            m_dragHovering = true;
            viewport()->update();
        }
        return;
    }
    event->ignore();
}

void HexEditorWidget::dragMoveEvent(QDragMoveEvent *event)
{
    if (m_fileDropEnabled && isEnabled() &&
        !extractDroppedLocalFile(event->mimeData()).isEmpty())
    {
        event->acceptProposedAction();
        return;
    }
    event->ignore();
}

void HexEditorWidget::dragLeaveEvent(QDragLeaveEvent *event)
{
    Q_UNUSED(event)
    if (m_dragHovering)
    {
        m_dragHovering = false;
        viewport()->update();
    }
}

void HexEditorWidget::dropEvent(QDropEvent *event)
{
    if (m_dragHovering)
    {
        m_dragHovering = false;
        viewport()->update();
    }
    if (!m_fileDropEnabled || !isEnabled())
    {
        event->ignore();
        return;
    }
    const QString path = extractDroppedLocalFile(event->mimeData());
    if (path.isEmpty())
    {
        event->ignore();
        return;
    }
    event->acceptProposedAction();
    emit fileDropped(path);
}

} // namespace CherryLink
