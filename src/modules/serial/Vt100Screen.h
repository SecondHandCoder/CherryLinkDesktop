#pragma once

#include <QByteArray>
#include <QString>
#include <QVector>
#include <cstdint>
#include <functional>

namespace CherryLink
{

/**
 * @brief VT100 / ANSI 终端屏幕状态机与单元格模型（支持回滚缓冲、备用屏、UTF-8 宽字符及 SGR 真彩色）
 */
class Vt100Screen final
{
public:
    enum class ColorKind : uint8_t
    {
        Default = 0,
        Indexed,
        Rgb
    };

    struct CellColor
    {
        ColorKind kind = ColorKind::Default;
        uint8_t index = 0;
        uint8_t r = 0;
        uint8_t g = 0;
        uint8_t b = 0;

        bool operator==(const CellColor &other) const
        {
            return kind == other.kind && index == other.index && r == other.r && g == other.g &&
                   b == other.b;
        }
    };

    struct TerminalCell
    {
        char32_t ch = U' ';
        uint8_t width = 1; // 1: normal, 2: wide char leading cell, 0: trailing placeholder
        CellColor fg;
        CellColor bg;
        bool bold = false;
        bool dim = false;
        bool italic = false;
        bool underline = false;
        bool inverse = false;
    };

    using ReplyCallback = std::function<void(const QByteArray &)>;

    explicit Vt100Screen(int cols = 100, int rows = 30, int scrollbackCapacity = 5000);
    ~Vt100Screen() = default;

    void setReplyCallback(ReplyCallback cb) { m_replyCallback = std::move(cb); }

    void resize(int cols, int rows);
    void clearAll();
    void reset();

    void feed(const QByteArray &data);

    int cols() const { return m_cols; }
    int rows() const { return m_rows; }
    int cursorCol() const { return m_cursorCol; }
    int cursorRow() const { return m_cursorRow; }
    bool cursorVisible() const { return m_cursorVisible; }
    bool appCursorKeys() const { return m_appCursorKeys; }
    bool alternateScreenActive() const { return m_alternateActive; }

    int scrollbackSize() const;
    int totalDisplayRows() const { return scrollbackSize() + m_rows; }
    const QVector<TerminalCell> &displayRow(int totalRowIndex) const;

    QString rowText(int totalRowIndex) const;
    QString extractText(int startTotalRow, int startCol, int endTotalRow, int endCol) const;

    static int codePointWidth(char32_t cp);

private:
    struct StyleAttr
    {
        CellColor fg;
        CellColor bg;
        bool bold = false;
        bool dim = false;
        bool italic = false;
        bool underline = false;
        bool inverse = false;
    };

    enum class ParserState
    {
        Ground = 0,
        Esc,
        EscHash,
        EscCharset,
        CsiEntry,
        CsiParam,
        Osc,
        OscEsc
    };

    void feedCodePoint(char32_t cp);
    void handleControlChar(char32_t cp);
    void handleEscFinal(char32_t cp);
    void handleCsiFinal(char32_t finalChar);
    void handleSgr(const QVector<int> &params);
    void handlePrivateMode(bool setMode, const QVector<int> &params);
    void putCodePoint(char32_t cp);

    void lineFeed();
    void reverseIndex();
    void scrollUp(int top, int bottom, int count, bool pushScrollback);
    void scrollDown(int top, int bottom, int count);
    void pushScrollbackRow(const QVector<TerminalCell> &row);
    void clearRowRange(QVector<QVector<TerminalCell>> &grid, int row, int colStart, int colEnd);
    QVector<TerminalCell> makeBlankRow(int cols) const;
    void saveCursor();
    void restoreCursor();
    void enterAlternateScreen();
    void exitAlternateScreen();
    QVector<int> parseCsiParams(const QString &raw, bool *isPrivateOut) const;

    int m_cols = 100;
    int m_rows = 30;
    int m_scrollbackCapacity = 5000;

    QVector<QVector<TerminalCell>> m_primaryGrid;
    QVector<QVector<TerminalCell>> m_altGrid;
    bool m_alternateActive = false;

    QVector<QVector<TerminalCell>> m_scrollbackRing;
    int m_sbHead = 0;
    int m_sbSize = 0;

    int m_cursorCol = 0;
    int m_cursorRow = 0;
    bool m_pendingWrap = false;
    int m_scrollTop = 0;
    int m_scrollBottom = 29;

    int m_savedCol = 0;
    int m_savedRow = 0;
    StyleAttr m_savedStyle;
    int m_altSavedCol = 0;
    int m_altSavedRow = 0;
    StyleAttr m_altSavedStyle;

    StyleAttr m_curStyle;
    bool m_cursorVisible = true;
    bool m_appCursorKeys = false;

    // Stateful UTF-8 decoder
    uint32_t m_utf8CodePoint = 0;
    int m_utf8Remaining = 0;
    uint32_t m_utf8MinCp = 0;

    // Escape parser
    ParserState m_state = ParserState::Ground;
    QString m_csiRaw;

    ReplyCallback m_replyCallback;
};

} // namespace CherryLink
