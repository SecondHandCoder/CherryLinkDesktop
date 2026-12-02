#pragma once

#include "modules/serial/SerialTypes.h"

#include <QByteArray>
#include <QString>
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
#include <QStringDecoder>
#else
#include <QTextCodec>
#endif
#include <QVector>
#include <cstdint>
#include <memory>

namespace CherryLink
{

/**
 * @brief Printf 模式环形缓冲行存储（支持 100,000+ 行高速入队、SGR 着色、流式多编码与增量过滤）
 */
class SerialLogBuffer final
{
public:
    enum class LogDirection : uint8_t
    {
        Rx = 0,
        Tx = 1
    };

    struct TextSpan
    {
        int start = 0;
        int length = 0;
        int8_t fgIndex = -1; // -1: default foreground, 0..15: ANSI color index
        bool bold = false;
    };

    struct LogLine
    {
        uint64_t seqId = 0;
        qint64 timestampMs = 0;
        LogDirection direction = LogDirection::Rx;
        QString text;
        QVector<TextSpan> spans;
    };

    explicit SerialLogBuffer(int capacity = 100000);
    ~SerialLogBuffer() = default;

    void setEncoding(SerialEncoding encoding);
    SerialEncoding encoding() const { return m_encoding; }

    void appendBytes(const QByteArray &data, qint64 timestampMs = -1);
    void appendTxBytes(const QByteArray &data, bool asHex = false, qint64 timestampMs = -1);
    void clear();

    void setShowTx(bool show);
    bool showTx() const { return m_showTx; }

    void setFilter(const QString &keyword, bool caseSensitive = false);
    QString filterKeyword() const { return m_filterKeyword; }
    bool isFilterActive() const { return !m_filterKeyword.isEmpty(); }
    bool isIndexFiltered() const { return !m_showTx || !m_filterKeyword.isEmpty(); }

    int totalLineCount() const { return m_size; }
    int visibleLineCount() const;
    const LogLine &visibleLineAt(int visibleRow) const;
    const LogLine &rawLineAt(int logicalRow) const;

    QString formatTimestamp(qint64 timestampMs) const;
    QString exportToText(bool includeTimestamp, bool filteredOnly) const;
    bool saveToFile(const QString &filePath, bool includeTimestamp, bool filteredOnly,
                    QString *errorOut = nullptr) const;

private:
    void resetDecoders();
    void appendTextChunk(const QString &chunk, qint64 timestampMs);
    void appendHexBytes(const QByteArray &data, qint64 timestampMs);
    void handleControlChar(QChar ch, qint64 timestampMs);
    void handleAnsiEscapeChar(QChar ch);
    void applySgrParams(const QString &paramStr);
    void ensureActiveLine(qint64 timestampMs);
    void commitPendingPartialLine();
    void pushCompletedLine(LogLine line);
    void appendStyledChar(QChar ch, qint64 timestampMs);
    void rebuildFilter();
    bool matchesFilter(const LogLine &line) const;
    void refreshTailFilterState();

    int m_capacity = 100000;
    QVector<LogLine> m_ring;
    int m_head = 0;
    int m_size = 0;
    uint64_t m_nextSeqId = 1;

    bool m_hasActiveLine = false;
    LogLine m_activeLine;
    int m_activeCursor = 0;
    bool m_activeLineCommittedToRing = false;

    SerialEncoding m_encoding = SerialEncoding::Utf8;
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    std::unique_ptr<QStringDecoder> m_utf8Decoder;
    std::unique_ptr<QStringDecoder> m_gbkDecoder;
#else
    std::unique_ptr<QTextDecoder> m_utf8Decoder;
    std::unique_ptr<QTextDecoder> m_gbkDecoder;
#endif

    // HEX mode state
    QByteArray m_hexPending;
    uint64_t m_hexOffset = 0;
    int m_hexActiveRingOffset = -1;

    // ANSI SGR parser state
    enum class AnsiState
    {
        Normal = 0,
        Esc,
        Csi,
        Osc,
        OscEsc
    };
    AnsiState m_ansiState = AnsiState::Normal;
    QString m_ansiParams;
    int8_t m_curFg = -1;
    bool m_curBold = false;

    // Filter state
    bool m_showTx = true;
    QString m_filterKeyword;
    bool m_filterCaseSensitive = false;
    QVector<int> m_filteredOffsets; // offsets relative to m_head
};

} // namespace CherryLink
