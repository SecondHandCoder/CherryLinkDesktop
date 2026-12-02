#include "modules/serial/Vt100Screen.h"

#include <QStringList>
#include <algorithm>

namespace CherryLink
{
namespace
{

const QVector<Vt100Screen::TerminalCell> &emptyTerminalRow()
{
    static const QVector<Vt100Screen::TerminalCell> kEmpty;
    return kEmpty;
}

bool isWideEastAsian(char32_t ucs)
{
    return (ucs >= 0x1100U && (ucs <= 0x115FU || ucs == 0x2329U || ucs == 0x232AU ||
                                (ucs >= 0x2E80U && ucs <= 0xA4CFU && ucs != 0x303FU) ||
                                (ucs >= 0xAC00U && ucs <= 0xD7A3U) ||
                                (ucs >= 0xF900U && ucs <= 0xFAFFU) ||
                                (ucs >= 0xFE10U && ucs <= 0xFE19U) ||
                                (ucs >= 0xFE30U && ucs <= 0xFE6FU) ||
                                (ucs >= 0xFF00U && ucs <= 0xFF60U) ||
                                (ucs >= 0xFFE0U && ucs <= 0xFFE6U) ||
                                (ucs >= 0x20000U && ucs <= 0x2FFFDU) ||
                                (ucs >= 0x30000U && ucs <= 0x3FFFDU)));
}

} // namespace

Vt100Screen::Vt100Screen(int cols, int rows, int scrollbackCapacity)
    : m_cols(qMax(10, cols))
    , m_rows(qMax(4, rows))
    , m_scrollbackCapacity(qMax(100, scrollbackCapacity))
{
    m_scrollbackRing.resize(m_scrollbackCapacity);
    reset();
}

int Vt100Screen::codePointWidth(char32_t cp)
{
    if (cp == 0 || cp < 0x20U || (cp >= 0x7FU && cp < 0xA0U))
    {
        return 0;
    }
    if ((cp >= 0x0300U && cp <= 0x036FU) || (cp >= 0xFE00U && cp <= 0xFE0FU) ||
        cp == 0x200DU)
    {
        return 0;
    }
    return isWideEastAsian(cp) ? 2 : 1;
}

QVector<Vt100Screen::TerminalCell> Vt100Screen::makeBlankRow(int cols) const
{
    QVector<TerminalCell> row(cols);
    for (TerminalCell &cell : row)
    {
        cell.ch = U' ';
        cell.width = 1;
        cell.bg = m_curStyle.bg;
    }
    return row;
}

void Vt100Screen::reset()
{
    m_alternateActive = false;
    m_primaryGrid.clear();
    m_primaryGrid.reserve(m_rows);
    for (int r = 0; r < m_rows; ++r)
    {
        m_primaryGrid.push_back(makeBlankRow(m_cols));
    }
    m_altGrid.clear();
    m_altGrid.reserve(m_rows);
    for (int r = 0; r < m_rows; ++r)
    {
        m_altGrid.push_back(makeBlankRow(m_cols));
    }

    m_sbHead = 0;
    m_sbSize = 0;
    m_cursorCol = 0;
    m_cursorRow = 0;
    m_pendingWrap = false;
    m_scrollTop = 0;
    m_scrollBottom = m_rows - 1;
    m_curStyle = StyleAttr{};
    m_savedCol = 0;
    m_savedRow = 0;
    m_savedStyle = StyleAttr{};
    m_altSavedCol = 0;
    m_altSavedRow = 0;
    m_altSavedStyle = StyleAttr{};
    m_cursorVisible = true;
    m_appCursorKeys = false;
    m_state = ParserState::Ground;
    m_csiRaw.clear();
    m_utf8Remaining = 0;
    m_utf8CodePoint = 0;
}

void Vt100Screen::clearAll()
{
    auto &grid = m_alternateActive ? m_altGrid : m_primaryGrid;
    for (int r = 0; r < m_rows; ++r)
    {
        grid[r] = makeBlankRow(m_cols);
    }
    if (!m_alternateActive)
    {
        m_sbHead = 0;
        m_sbSize = 0;
    }
    m_cursorCol = 0;
    m_cursorRow = 0;
    m_pendingWrap = false;
}

void Vt100Screen::resize(int cols, int rows)
{
    cols = qMax(10, cols);
    rows = qMax(4, rows);
    if (cols == m_cols && rows == m_rows)
    {
        return;
    }

    auto resizeGrid = [&](QVector<QVector<TerminalCell>> &grid) {
        QVector<QVector<TerminalCell>> next(rows);
        const int copyRows = qMin(rows, grid.size());
        for (int r = 0; r < rows; ++r)
        {
            next[r] = makeBlankRow(cols);
            if (r < copyRows)
            {
                const int copyCols = qMin(cols, grid[r].size());
                for (int c = 0; c < copyCols; ++c)
                {
                    next[r][c] = grid[r][c];
                }
                if (copyCols > 0 && next[r][copyCols - 1].width == 2)
                {
                    next[r][copyCols - 1].ch = U' ';
                    next[r][copyCols - 1].width = 1;
                }
            }
        }
        grid = std::move(next);
    };

    resizeGrid(m_primaryGrid);
    resizeGrid(m_altGrid);
    m_cols = cols;
    m_rows = rows;
    m_cursorCol = qBound(0, m_cursorCol, m_cols - 1);
    m_cursorRow = qBound(0, m_cursorRow, m_rows - 1);
    m_pendingWrap = false;
    m_scrollTop = 0;
    m_scrollBottom = m_rows - 1;
}

void Vt100Screen::feed(const QByteArray &data)
{
    for (char raw : data)
    {
        const uint8_t b = static_cast<uint8_t>(raw);
        if (m_utf8Remaining > 0)
        {
            if ((b & 0xC0U) == 0x80U)
            {
                m_utf8CodePoint = (m_utf8CodePoint << 6U) | (b & 0x3FU);
                --m_utf8Remaining;
                if (m_utf8Remaining == 0)
                {
                    if (m_utf8CodePoint >= m_utf8MinCp && m_utf8CodePoint <= 0x10FFFFU &&
                        (m_utf8CodePoint < 0xD800U || m_utf8CodePoint > 0xDFFFU))
                    {
                        feedCodePoint(static_cast<char32_t>(m_utf8CodePoint));
                    }
                    else
                    {
                        feedCodePoint(U'\uFFFD');
                    }
                }
                continue;
            }
            // Invalid continuation byte: emit replacement & process current byte fresh
            m_utf8Remaining = 0;
            feedCodePoint(U'\uFFFD');
        }

        if (b < 0x80U)
        {
            feedCodePoint(static_cast<char32_t>(b));
        }
        else if ((b & 0xE0U) == 0xC0U)
        {
            m_utf8CodePoint = b & 0x1FU;
            m_utf8Remaining = 1;
            m_utf8MinCp = 0x80U;
        }
        else if ((b & 0xF0U) == 0xE0U)
        {
            m_utf8CodePoint = b & 0x0FU;
            m_utf8Remaining = 2;
            m_utf8MinCp = 0x800U;
        }
        else if ((b & 0xF8U) == 0xF0U)
        {
            m_utf8CodePoint = b & 0x07U;
            m_utf8Remaining = 3;
            m_utf8MinCp = 0x10000U;
        }
        else
        {
            feedCodePoint(U'\uFFFD');
        }
    }
}

void Vt100Screen::feedCodePoint(char32_t cp)
{
    if (m_state == ParserState::Ground)
    {
        if (cp == 0x1BU || cp < 0x20U || cp == 0x7FU)
        {
            handleControlChar(cp);
        }
        else
        {
            putCodePoint(cp);
        }
        return;
    }

    switch (m_state)
    {
    case ParserState::Esc:
        if (cp == U'[')
        {
            m_state = ParserState::CsiEntry;
            m_csiRaw.clear();
        }
        else if (cp == U']')
        {
            m_state = ParserState::Osc;
        }
        else if (cp == U'#')
        {
            m_state = ParserState::EscHash;
        }
        else if (cp == U'(' || cp == U')' || cp == U'*' || cp == U'+')
        {
            m_state = ParserState::EscCharset;
        }
        else if (cp == 0x1BU)
        {
            m_state = ParserState::Esc;
        }
        else
        {
            handleEscFinal(cp);
            m_state = ParserState::Ground;
        }
        break;
    case ParserState::EscHash:
    case ParserState::EscCharset:
        m_state = ParserState::Ground;
        break;
    case ParserState::CsiEntry:
    case ParserState::CsiParam:
        if (cp == 0x1BU)
        {
            m_state = ParserState::Esc;
            m_csiRaw.clear();
        }
        else if (cp < 0x20U)
        {
            handleControlChar(cp);
        }
        else if (cp >= 0x40U && cp <= 0x7EU)
        {
            handleCsiFinal(cp);
            m_state = ParserState::Ground;
            m_csiRaw.clear();
        }
        else
        {
            if (m_csiRaw.size() < 96)
            {
                m_csiRaw.append(QChar(static_cast<ushort>(cp)));
            }
            m_state = ParserState::CsiParam;
        }
        break;
    case ParserState::Osc:
        if (cp == 0x07U)
        {
            m_state = ParserState::Ground;
        }
        else if (cp == 0x1BU)
        {
            m_state = ParserState::OscEsc;
        }
        break;
    case ParserState::OscEsc:
        if (cp == U'\\')
        {
            m_state = ParserState::Ground;
        }
        else
        {
            m_state = ParserState::Osc;
        }
        break;
    case ParserState::Ground:
        break;
    }
}

void Vt100Screen::handleControlChar(char32_t cp)
{
    switch (cp)
    {
    case 0x07U: // BEL
        break;
    case 0x08U: // BS
        m_pendingWrap = false;
        if (m_cursorCol > 0)
        {
            --m_cursorCol;
        }
        break;
    case 0x09U: // HT
    {
        m_pendingWrap = false;
        const int nextTab = ((m_cursorCol / 8) + 1) * 8;
        m_cursorCol = qMin(m_cols - 1, nextTab);
        break;
    }
    case 0x0AU: // LF
    case 0x0BU: // VT
    case 0x0CU: // FF
        lineFeed();
        break;
    case 0x0DU: // CR
        m_cursorCol = 0;
        m_pendingWrap = false;
        break;
    case 0x1BU: // ESC
        m_state = ParserState::Esc;
        break;
    default:
        break;
    }
}

void Vt100Screen::handleEscFinal(char32_t cp)
{
    switch (cp)
    {
    case U'7':
        saveCursor();
        break;
    case U'8':
        restoreCursor();
        break;
    case U'D': // IND
        lineFeed();
        break;
    case U'E': // NEL
        m_cursorCol = 0;
        lineFeed();
        break;
    case U'M': // RI
        reverseIndex();
        break;
    case U'c': // RIS
        reset();
        break;
    default:
        break;
    }
}

QVector<int> Vt100Screen::parseCsiParams(const QString &raw, bool *isPrivateOut) const
{
    QString body = raw;
    bool isPrivate = false;
    if (body.startsWith(QLatin1Char('?')))
    {
        isPrivate = true;
        body.remove(0, 1);
    }
    if (isPrivateOut)
    {
        *isPrivateOut = isPrivate;
    }

    // Strip any intermediate trailing bytes like space/'!'/'>'
    while (!body.isEmpty() && !body.at(body.size() - 1).isDigit() &&
           body.at(body.size() - 1) != QLatin1Char(';'))
    {
        body.chop(1);
    }

    QVector<int> params;
    if (body.isEmpty())
    {
        return params;
    }
    const QStringList parts = body.split(QLatin1Char(';'), Qt::KeepEmptyParts);
    params.reserve(parts.size());
    for (const QString &part : parts)
    {
        bool ok = false;
        const int v = part.isEmpty() ? 0 : part.toInt(&ok);
        params.push_back(ok ? v : 0);
    }
    return params;
}

void Vt100Screen::handleCsiFinal(char32_t finalChar)
{
    bool isPrivate = false;
    const QVector<int> params = parseCsiParams(m_csiRaw, &isPrivate);
    auto paramOr = [&](int idx, int defVal) -> int {
        if (idx < params.size() && params.at(idx) > 0)
        {
            return params.at(idx);
        }
        return defVal;
    };
    auto paramZeroOr = [&](int idx, int defVal) -> int {
        if (idx < params.size())
        {
            return params.at(idx);
        }
        return defVal;
    };

    if (isPrivate)
    {
        if (finalChar == U'h' || finalChar == U'l')
        {
            handlePrivateMode(finalChar == U'h', params);
        }
        return;
    }

    auto &grid = m_alternateActive ? m_altGrid : m_primaryGrid;

    switch (finalChar)
    {
    case U'A': // CUU
        m_pendingWrap = false;
        m_cursorRow = qMax(m_scrollTop, m_cursorRow - paramOr(0, 1));
        break;
    case U'B': // CUD
        m_pendingWrap = false;
        m_cursorRow = qMin(m_scrollBottom, m_cursorRow + paramOr(0, 1));
        break;
    case U'C': // CUF
        m_pendingWrap = false;
        m_cursorCol = qMin(m_cols - 1, m_cursorCol + paramOr(0, 1));
        break;
    case U'D': // CUB
        m_pendingWrap = false;
        m_cursorCol = qMax(0, m_cursorCol - paramOr(0, 1));
        break;
    case U'E': // CNL
        m_pendingWrap = false;
        m_cursorRow = qMin(m_scrollBottom, m_cursorRow + paramOr(0, 1));
        m_cursorCol = 0;
        break;
    case U'F': // CPL
        m_pendingWrap = false;
        m_cursorRow = qMax(m_scrollTop, m_cursorRow - paramOr(0, 1));
        m_cursorCol = 0;
        break;
    case U'G': // CHA
        m_pendingWrap = false;
        m_cursorCol = qBound(0, paramOr(0, 1) - 1, m_cols - 1);
        break;
    case U'd': // VPA
        m_pendingWrap = false;
        m_cursorRow = qBound(0, paramOr(0, 1) - 1, m_rows - 1);
        break;
    case U'H': // CUP
    case U'f': // HVP
        m_pendingWrap = false;
        m_cursorRow = qBound(0, paramOr(0, 1) - 1, m_rows - 1);
        m_cursorCol = qBound(0, paramOr(1, 1) - 1, m_cols - 1);
        break;
    case U'J': // ED
    {
        const int mode = paramZeroOr(0, 0);
        if (mode == 0)
        {
            clearRowRange(grid, m_cursorRow, m_cursorCol, m_cols);
            for (int r = m_cursorRow + 1; r < m_rows; ++r)
            {
                clearRowRange(grid, r, 0, m_cols);
            }
        }
        else if (mode == 1)
        {
            for (int r = 0; r < m_cursorRow; ++r)
            {
                clearRowRange(grid, r, 0, m_cols);
            }
            clearRowRange(grid, m_cursorRow, 0, m_cursorCol + 1);
        }
        else if (mode == 2 || mode == 3)
        {
            for (int r = 0; r < m_rows; ++r)
            {
                clearRowRange(grid, r, 0, m_cols);
            }
            if (mode == 3 && !m_alternateActive)
            {
                m_sbHead = 0;
                m_sbSize = 0;
            }
        }
        break;
    }
    case U'K': // EL
    {
        const int mode = paramZeroOr(0, 0);
        if (mode == 0)
        {
            clearRowRange(grid, m_cursorRow, m_cursorCol, m_cols);
        }
        else if (mode == 1)
        {
            clearRowRange(grid, m_cursorRow, 0, m_cursorCol + 1);
        }
        else if (mode == 2)
        {
            clearRowRange(grid, m_cursorRow, 0, m_cols);
        }
        break;
    }
    case U'X': // ECH
    {
        const int n = paramOr(0, 1);
        clearRowRange(grid, m_cursorRow, m_cursorCol, qMin(m_cols, m_cursorCol + n));
        break;
    }
    case U'L': // IL
        if (m_cursorRow >= m_scrollTop && m_cursorRow <= m_scrollBottom)
        {
            scrollDown(m_cursorRow, m_scrollBottom, paramOr(0, 1));
        }
        break;
    case U'M': // DL
        if (m_cursorRow >= m_scrollTop && m_cursorRow <= m_scrollBottom)
        {
            scrollUp(m_cursorRow, m_scrollBottom, paramOr(0, 1), false);
        }
        break;
    case U'@': // ICH
    {
        const int n = qMin(paramOr(0, 1), m_cols - m_cursorCol);
        auto &row = grid[m_cursorRow];
        for (int c = m_cols - 1; c >= m_cursorCol + n; --c)
        {
            row[c] = row[c - n];
        }
        clearRowRange(grid, m_cursorRow, m_cursorCol, m_cursorCol + n);
        break;
    }
    case U'P': // DCH
    {
        const int n = qMin(paramOr(0, 1), m_cols - m_cursorCol);
        auto &row = grid[m_cursorRow];
        for (int c = m_cursorCol; c < m_cols - n; ++c)
        {
            row[c] = row[c + n];
        }
        clearRowRange(grid, m_cursorRow, m_cols - n, m_cols);
        break;
    }
    case U'S': // SU
        scrollUp(m_scrollTop, m_scrollBottom, paramOr(0, 1), !m_alternateActive && m_scrollTop == 0);
        break;
    case U'T': // SD
        scrollDown(m_scrollTop, m_scrollBottom, paramOr(0, 1));
        break;
    case U'r': // DECSTBM
    {
        int top = paramOr(0, 1) - 1;
        int bottom = paramOr(1, m_rows) - 1;
        top = qBound(0, top, m_rows - 1);
        bottom = qBound(0, bottom, m_rows - 1);
        if (top < bottom)
        {
            m_scrollTop = top;
            m_scrollBottom = bottom;
        }
        else
        {
            m_scrollTop = 0;
            m_scrollBottom = m_rows - 1;
        }
        m_cursorRow = 0;
        m_cursorCol = 0;
        m_pendingWrap = false;
        break;
    }
    case U's': // SCOSC
        saveCursor();
        break;
    case U'u': // SCORC
        restoreCursor();
        break;
    case U'm': // SGR
        handleSgr(params);
        break;
    case U'n': // DSR
    {
        const int code = paramZeroOr(0, 0);
        if (code == 6 && m_replyCallback)
        {
            const QByteArray reply =
                QStringLiteral("\x1b[%1;%2R").arg(m_cursorRow + 1).arg(m_cursorCol + 1).toLatin1();
            m_replyCallback(reply);
        }
        else if (code == 5 && m_replyCallback)
        {
            m_replyCallback(QByteArrayLiteral("\x1b[0n"));
        }
        break;
    }
    default:
        break;
    }
}

void Vt100Screen::handleSgr(const QVector<int> &params)
{
    if (params.isEmpty())
    {
        m_curStyle = StyleAttr{};
        return;
    }

    for (int i = 0; i < params.size(); ++i)
    {
        const int p = params.at(i);
        if (p == 0)
        {
            m_curStyle = StyleAttr{};
        }
        else if (p == 1)
        {
            m_curStyle.bold = true;
        }
        else if (p == 2)
        {
            m_curStyle.dim = true;
        }
        else if (p == 3)
        {
            m_curStyle.italic = true;
        }
        else if (p == 4)
        {
            m_curStyle.underline = true;
        }
        else if (p == 7)
        {
            m_curStyle.inverse = true;
        }
        else if (p == 22)
        {
            m_curStyle.bold = false;
            m_curStyle.dim = false;
        }
        else if (p == 23)
        {
            m_curStyle.italic = false;
        }
        else if (p == 24)
        {
            m_curStyle.underline = false;
        }
        else if (p == 27)
        {
            m_curStyle.inverse = false;
        }
        else if (p >= 30 && p <= 37)
        {
            m_curStyle.fg = {ColorKind::Indexed, static_cast<uint8_t>(p - 30), 0, 0, 0};
        }
        else if (p == 39)
        {
            m_curStyle.fg = CellColor{};
        }
        else if (p >= 40 && p <= 47)
        {
            m_curStyle.bg = {ColorKind::Indexed, static_cast<uint8_t>(p - 40), 0, 0, 0};
        }
        else if (p == 49)
        {
            m_curStyle.bg = CellColor{};
        }
        else if (p >= 90 && p <= 97)
        {
            m_curStyle.fg = {ColorKind::Indexed, static_cast<uint8_t>(8 + (p - 90)), 0, 0, 0};
        }
        else if (p >= 100 && p <= 107)
        {
            m_curStyle.bg = {ColorKind::Indexed, static_cast<uint8_t>(8 + (p - 100)), 0, 0, 0};
        }
        else if ((p == 38 || p == 48) && i + 1 < params.size())
        {
            const bool isFg = (p == 38);
            const int mode = params.at(i + 1);
            if (mode == 5 && i + 2 < params.size())
            {
                const int idx = qBound(0, params.at(i + 2), 255);
                CellColor c{ColorKind::Indexed, static_cast<uint8_t>(idx), 0, 0, 0};
                if (isFg)
                {
                    m_curStyle.fg = c;
                }
                else
                {
                    m_curStyle.bg = c;
                }
                i += 2;
            }
            else if (mode == 2 && i + 4 < params.size())
            {
                CellColor c{ColorKind::Rgb,
                            0,
                            static_cast<uint8_t>(qBound(0, params.at(i + 2), 255)),
                            static_cast<uint8_t>(qBound(0, params.at(i + 3), 255)),
                            static_cast<uint8_t>(qBound(0, params.at(i + 4), 255))};
                if (isFg)
                {
                    m_curStyle.fg = c;
                }
                else
                {
                    m_curStyle.bg = c;
                }
                i += 4;
            }
        }
    }
}

void Vt100Screen::handlePrivateMode(bool setMode, const QVector<int> &params)
{
    for (int p : params)
    {
        switch (p)
        {
        case 1: // DECCKM
            m_appCursorKeys = setMode;
            break;
        case 25: // DECTCEM
            m_cursorVisible = setMode;
            break;
        case 47:
        case 1047:
        case 1049:
            if (setMode)
            {
                if (p == 1049)
                {
                    m_altSavedCol = m_cursorCol;
                    m_altSavedRow = m_cursorRow;
                    m_altSavedStyle = m_curStyle;
                }
                enterAlternateScreen();
            }
            else
            {
                exitAlternateScreen();
                if (p == 1049)
                {
                    m_cursorCol = qBound(0, m_altSavedCol, m_cols - 1);
                    m_cursorRow = qBound(0, m_altSavedRow, m_rows - 1);
                    m_curStyle = m_altSavedStyle;
                }
            }
            break;
        default:
            break;
        }
    }
}

void Vt100Screen::enterAlternateScreen()
{
    if (m_alternateActive)
    {
        return;
    }
    m_alternateActive = true;
    for (int r = 0; r < m_rows; ++r)
    {
        m_altGrid[r] = makeBlankRow(m_cols);
    }
    m_cursorCol = 0;
    m_cursorRow = 0;
    m_pendingWrap = false;
    m_scrollTop = 0;
    m_scrollBottom = m_rows - 1;
}

void Vt100Screen::exitAlternateScreen()
{
    if (!m_alternateActive)
    {
        return;
    }
    m_alternateActive = false;
    m_pendingWrap = false;
    m_scrollTop = 0;
    m_scrollBottom = m_rows - 1;
}

void Vt100Screen::saveCursor()
{
    m_savedCol = m_cursorCol;
    m_savedRow = m_cursorRow;
    m_savedStyle = m_curStyle;
}

void Vt100Screen::restoreCursor()
{
    m_cursorCol = qBound(0, m_savedCol, m_cols - 1);
    m_cursorRow = qBound(0, m_savedRow, m_rows - 1);
    m_curStyle = m_savedStyle;
    m_pendingWrap = false;
}

void Vt100Screen::putCodePoint(char32_t cp)
{
    const int w = codePointWidth(cp);
    if (w == 0)
    {
        return;
    }

    auto &grid = m_alternateActive ? m_altGrid : m_primaryGrid;

    if (m_pendingWrap)
    {
        m_cursorCol = 0;
        lineFeed();
        m_pendingWrap = false;
    }

    if (w == 2 && m_cursorCol + 1 >= m_cols)
    {
        // Wide character won't fit at last column: wrap first
        clearRowRange(grid, m_cursorRow, m_cursorCol, m_cols);
        m_cursorCol = 0;
        lineFeed();
    }

    // Clear broken wide-character neighbors before overwriting
    auto &row = grid[m_cursorRow];
    if (row[m_cursorCol].width == 0 && m_cursorCol > 0)
    {
        row[m_cursorCol - 1].ch = U' ';
        row[m_cursorCol - 1].width = 1;
    }
    if (row[m_cursorCol].width == 2 && m_cursorCol + 1 < m_cols)
    {
        row[m_cursorCol + 1].ch = U' ';
        row[m_cursorCol + 1].width = 1;
    }

    TerminalCell cell;
    cell.ch = cp;
    cell.width = static_cast<uint8_t>(w);
    cell.fg = m_curStyle.fg;
    cell.bg = m_curStyle.bg;
    cell.bold = m_curStyle.bold;
    cell.dim = m_curStyle.dim;
    cell.italic = m_curStyle.italic;
    cell.underline = m_curStyle.underline;
    cell.inverse = m_curStyle.inverse;
    row[m_cursorCol] = cell;

    if (w == 2 && m_cursorCol + 1 < m_cols)
    {
        if (row[m_cursorCol + 1].width == 2 && m_cursorCol + 2 < m_cols)
        {
            row[m_cursorCol + 2].ch = U' ';
            row[m_cursorCol + 2].width = 1;
        }
        TerminalCell trail = cell;
        trail.ch = 0;
        trail.width = 0;
        row[m_cursorCol + 1] = trail;
    }

    if (m_cursorCol + w >= m_cols)
    {
        m_pendingWrap = true;
    }
    else
    {
        m_cursorCol += w;
    }
}

void Vt100Screen::lineFeed()
{
    m_pendingWrap = false;
    if (m_cursorRow == m_scrollBottom)
    {
        scrollUp(m_scrollTop, m_scrollBottom, 1, !m_alternateActive && m_scrollTop == 0);
    }
    else if (m_cursorRow + 1 < m_rows)
    {
        ++m_cursorRow;
    }
}

void Vt100Screen::reverseIndex()
{
    m_pendingWrap = false;
    if (m_cursorRow == m_scrollTop)
    {
        scrollDown(m_scrollTop, m_scrollBottom, 1);
    }
    else if (m_cursorRow > 0)
    {
        --m_cursorRow;
    }
}

void Vt100Screen::scrollUp(int top, int bottom, int count, bool pushScrollback)
{
    auto &grid = m_alternateActive ? m_altGrid : m_primaryGrid;
    top = qBound(0, top, m_rows - 1);
    bottom = qBound(0, bottom, m_rows - 1);
    if (top >= bottom || count <= 0)
    {
        return;
    }
    count = qMin(count, bottom - top + 1);

    if (pushScrollback && !m_alternateActive)
    {
        for (int i = 0; i < count; ++i)
        {
            pushScrollbackRow(grid[top + i]);
        }
    }

    for (int r = top; r <= bottom - count; ++r)
    {
        grid[r] = std::move(grid[r + count]);
    }
    for (int r = bottom - count + 1; r <= bottom; ++r)
    {
        grid[r] = makeBlankRow(m_cols);
    }
}

void Vt100Screen::scrollDown(int top, int bottom, int count)
{
    auto &grid = m_alternateActive ? m_altGrid : m_primaryGrid;
    top = qBound(0, top, m_rows - 1);
    bottom = qBound(0, bottom, m_rows - 1);
    if (top >= bottom || count <= 0)
    {
        return;
    }
    count = qMin(count, bottom - top + 1);

    for (int r = bottom; r >= top + count; --r)
    {
        grid[r] = std::move(grid[r - count]);
    }
    for (int r = top; r < top + count; ++r)
    {
        grid[r] = makeBlankRow(m_cols);
    }
}

void Vt100Screen::pushScrollbackRow(const QVector<TerminalCell> &row)
{
    if (m_sbSize < m_scrollbackCapacity)
    {
        const int idx = (m_sbHead + m_sbSize) % m_scrollbackCapacity;
        m_scrollbackRing[idx] = row;
        ++m_sbSize;
    }
    else
    {
        m_scrollbackRing[m_sbHead] = row;
        m_sbHead = (m_sbHead + 1) % m_scrollbackCapacity;
    }
}

void Vt100Screen::clearRowRange(QVector<QVector<TerminalCell>> &grid, int row, int colStart,
                                int colEnd)
{
    if (row < 0 || row >= m_rows)
    {
        return;
    }
    colStart = qBound(0, colStart, m_cols);
    colEnd = qBound(colStart, colEnd, m_cols);
    for (int c = colStart; c < colEnd; ++c)
    {
        TerminalCell blank;
        blank.ch = U' ';
        blank.width = 1;
        blank.bg = m_curStyle.bg;
        grid[row][c] = blank;
    }
}

int Vt100Screen::scrollbackSize() const
{
    return m_alternateActive ? 0 : m_sbSize;
}

const QVector<Vt100Screen::TerminalCell> &Vt100Screen::displayRow(int totalRowIndex) const
{
    const int sb = scrollbackSize();
    if (totalRowIndex < 0)
    {
        return emptyTerminalRow();
    }
    if (totalRowIndex < sb)
    {
        const int idx = (m_sbHead + totalRowIndex) % m_scrollbackCapacity;
        return m_scrollbackRing.at(idx);
    }
    const int screenRow = totalRowIndex - sb;
    const auto &grid = m_alternateActive ? m_altGrid : m_primaryGrid;
    if (screenRow >= grid.size())
    {
        return emptyTerminalRow();
    }
    return grid.at(screenRow);
}

QString Vt100Screen::rowText(int totalRowIndex) const
{
    const auto &row = displayRow(totalRowIndex);
    QString out;
    out.reserve(row.size());
    for (const TerminalCell &cell : row)
    {
        if (cell.width == 0 || cell.ch == 0)
        {
            continue;
        }
        out += QString::fromUcs4(&cell.ch, 1);
    }
    while (out.endsWith(QLatin1Char(' ')))
    {
        out.chop(1);
    }
    return out;
}

QString Vt100Screen::extractText(int startTotalRow, int startCol, int endTotalRow, int endCol) const
{
    const int maxRow = totalDisplayRows() - 1;
    if (maxRow < 0)
    {
        return QString();
    }
    startTotalRow = qBound(0, startTotalRow, maxRow);
    endTotalRow = qBound(0, endTotalRow, maxRow);
    if (startTotalRow > endTotalRow || (startTotalRow == endTotalRow && startCol > endCol))
    {
        std::swap(startTotalRow, endTotalRow);
        std::swap(startCol, endCol);
    }

    QStringList lines;
    for (int r = startTotalRow; r <= endTotalRow; ++r)
    {
        const auto &row = displayRow(r);
        const int cBeg = (r == startTotalRow) ? qBound(0, startCol, row.size()) : 0;
        const int cEnd = (r == endTotalRow) ? qBound(0, endCol + 1, row.size()) : row.size();
        QString line;
        for (int c = cBeg; c < cEnd; ++c)
        {
            const TerminalCell &cell = row.at(c);
            if (cell.width == 0 || cell.ch == 0)
            {
                continue;
            }
            line += QString::fromUcs4(&cell.ch, 1);
        }
        while (line.endsWith(QLatin1Char(' ')))
        {
            line.chop(1);
        }
        lines.push_back(line);
    }
    return lines.join(QLatin1Char('\n'));
}

} // namespace CherryLink
