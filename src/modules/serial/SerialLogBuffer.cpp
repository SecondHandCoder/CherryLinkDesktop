#include "modules/serial/SerialLogBuffer.h"

#include <QDateTime>
#include <QFile>
#include <QSaveFile>
#include <QTextStream>
#include <algorithm>

namespace CherryLink
{
namespace
{

const SerialLogBuffer::LogLine &emptyLogLine()
{
    static const SerialLogBuffer::LogLine kEmpty;
    return kEmpty;
}

#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
std::unique_ptr<QStringDecoder> makeGbkDecoder()
{
    auto dec = std::make_unique<QStringDecoder>("GB18030");
    if (dec->isValid())
    {
        return dec;
    }
    dec = std::make_unique<QStringDecoder>("GBK");
    if (dec->isValid())
    {
        return dec;
    }
    return std::make_unique<QStringDecoder>(QStringDecoder::System);
}
#else
std::unique_ptr<QTextDecoder> makeUtf8Decoder()
{
    QTextCodec *codec = QTextCodec::codecForName("UTF-8");
    if (!codec)
    {
        codec = QTextCodec::codecForLocale();
    }
    return std::unique_ptr<QTextDecoder>(codec->makeDecoder());
}

std::unique_ptr<QTextDecoder> makeGbkDecoder()
{
    QTextCodec *codec = QTextCodec::codecForName("GB18030");
    if (!codec)
    {
        codec = QTextCodec::codecForName("GBK");
    }
    if (!codec)
    {
        codec = QTextCodec::codecForLocale();
    }
    return std::unique_ptr<QTextDecoder>(codec->makeDecoder());
}
#endif

QString buildHexDumpLine(uint64_t baseOffset, const QByteArray &bytes)
{
    QString line;
    line.reserve(80);
    line += QStringLiteral("%1  ").arg(baseOffset, 8, 16, QLatin1Char('0')).toUpper();

    for (int i = 0; i < 16; ++i)
    {
        if (i == 8)
        {
            line += QLatin1Char(' ');
        }
        if (i < bytes.size())
        {
            const uint8_t b = static_cast<uint8_t>(bytes.at(i));
            line += QStringLiteral("%1 ").arg(b, 2, 16, QLatin1Char('0')).toUpper();
        }
        else
        {
            line += QStringLiteral("   ");
        }
    }

    line += QStringLiteral(" |");
    for (int i = 0; i < bytes.size(); ++i)
    {
        const uint8_t b = static_cast<uint8_t>(bytes.at(i));
        if (b >= 0x20U && b <= 0x7EU)
        {
            line += QChar::fromLatin1(static_cast<char>(b));
        }
        else
        {
            line += QLatin1Char('.');
        }
    }
    line += QLatin1Char('|');
    return line;
}

} // namespace

SerialLogBuffer::SerialLogBuffer(int capacity)
    : m_capacity(qMax(2, capacity))
{
    m_ring.resize(m_capacity);
    resetDecoders();
}

void SerialLogBuffer::resetDecoders()
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    m_utf8Decoder = std::make_unique<QStringDecoder>(QStringDecoder::Utf8);
#else
    m_utf8Decoder = makeUtf8Decoder();
#endif
    m_gbkDecoder = makeGbkDecoder();
}

void SerialLogBuffer::setEncoding(SerialEncoding encoding)
{
    if (m_encoding == encoding)
    {
        return;
    }
    if (m_encoding == SerialEncoding::Hex && !m_hexPending.isEmpty())
    {
        m_hexOffset += static_cast<uint64_t>(m_hexPending.size());
        m_hexPending.clear();
        m_hexActiveRingOffset = -1;
    }
    m_encoding = encoding;
    resetDecoders();
    m_ansiState = AnsiState::Normal;
    m_ansiParams.clear();
}

void SerialLogBuffer::clear()
{
    m_head = 0;
    m_size = 0;
    m_nextSeqId = 1;
    m_hasActiveLine = false;
    m_activeLine = LogLine{};
    m_activeCursor = 0;
    m_activeLineCommittedToRing = false;
    m_hexPending.clear();
    m_hexOffset = 0;
    m_hexActiveRingOffset = -1;
    m_ansiState = AnsiState::Normal;
    m_ansiParams.clear();
    m_curFg = -1;
    m_curBold = false;
    m_filteredOffsets.clear();
    resetDecoders();
}

void SerialLogBuffer::appendBytes(const QByteArray &data, qint64 timestampMs)
{
    if (data.isEmpty())
    {
        return;
    }
    const qint64 ts = (timestampMs >= 0) ? timestampMs : QDateTime::currentMSecsSinceEpoch();

    if (m_encoding == SerialEncoding::Hex)
    {
        appendHexBytes(data, ts);
        return;
    }

    QString decoded;
    switch (m_encoding)
    {
    case SerialEncoding::Utf8:
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
        decoded = (*m_utf8Decoder)(data);
#else
        decoded = m_utf8Decoder->toUnicode(data);
#endif
        break;
    case SerialEncoding::Gbk:
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
        decoded = (*m_gbkDecoder)(data);
#else
        decoded = m_gbkDecoder->toUnicode(data);
#endif
        break;
    case SerialEncoding::Ascii:
    default:
    {
        decoded.reserve(data.size());
        for (char raw : data)
        {
            const uint8_t b = static_cast<uint8_t>(raw);
            if ((b >= 0x20U && b <= 0x7EU) || b == '\r' || b == '\n' || b == '\t' || b == 0x1BU)
            {
                decoded.append(QChar::fromLatin1(raw));
            }
            else
            {
                decoded.append(QLatin1Char('.'));
            }
        }
        break;
    }
    }

    if (!decoded.isEmpty())
    {
        appendTextChunk(decoded, ts);
    }
}

void SerialLogBuffer::appendTxBytes(const QByteArray &data, bool asHex, qint64 timestampMs)
{
    if (data.isEmpty())
    {
        return;
    }
    const qint64 ts = (timestampMs >= 0) ? timestampMs : QDateTime::currentMSecsSinceEpoch();

    // Seal any partial RX line so TX log stays on a clean separate row
    if (m_hasActiveLine)
    {
        commitPendingPartialLine();
        m_hasActiveLine = false;
        m_activeLine = LogLine{};
        m_activeCursor = 0;
        m_activeLineCommittedToRing = false;
    }
    if (!m_hexPending.isEmpty())
    {
        m_hexOffset += static_cast<uint64_t>(m_hexPending.size());
        m_hexPending.clear();
        m_hexActiveRingOffset = -1;
    }

    if (asHex || m_encoding == SerialEncoding::Hex)
    {
        LogLine line;
        line.seqId = m_nextSeqId++;
        line.timestampMs = ts;
        line.direction = LogDirection::Tx;
        line.text = QString::fromLatin1(data.toHex(' ').toUpper());
        line.spans.push_back({0, static_cast<int>(line.text.size()), -1, false});
        pushCompletedLine(std::move(line));
        return;
    }

    QString text;
    if (m_encoding == SerialEncoding::Gbk)
    {
        auto gbk = makeGbkDecoder();
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
        text = (*gbk)(data);
#else
        text = gbk->toUnicode(data);
#endif
    }
    else if (m_encoding == SerialEncoding::Ascii)
    {
        text.reserve(data.size());
        for (char raw : data)
        {
            const uint8_t b = static_cast<uint8_t>(raw);
            if ((b >= 0x20U && b <= 0x7EU) || b == '\r' || b == '\n' || b == '\t')
            {
                text.append(QChar::fromLatin1(raw));
            }
            else
            {
                text.append(QLatin1Char('.'));
            }
        }
    }
    else
    {
        text = QString::fromUtf8(data);
    }

    text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    text.replace(QLatin1Char('\r'), QLatin1Char('\n'));
    QStringList rows = text.split(QLatin1Char('\n'), Qt::KeepEmptyParts);
    if (rows.size() > 1 && rows.last().isEmpty())
    {
        rows.removeLast();
    }
    for (const QString &r : rows)
    {
        LogLine line;
        line.seqId = m_nextSeqId++;
        line.timestampMs = ts;
        line.direction = LogDirection::Tx;
        line.text = r.isEmpty() ? QStringLiteral("<EOL>") : r;
        line.spans.push_back({0, static_cast<int>(line.text.size()), -1, false});
        pushCompletedLine(std::move(line));
    }
}

void SerialLogBuffer::setShowTx(bool show)
{
    if (m_showTx == show)
    {
        return;
    }
    m_showTx = show;
    rebuildFilter();
}

void SerialLogBuffer::appendHexBytes(const QByteArray &data, qint64 timestampMs)
{
    // Commit any active text line before appending hex dump rows
    if (m_hasActiveLine)
    {
        m_hasActiveLine = false;
        m_activeLine = LogLine{};
        m_activeCursor = 0;
        m_activeLineCommittedToRing = false;
    }

    int pos = 0;
    while (pos < data.size())
    {
        const int need = 16 - m_hexPending.size();
        const int take = qMin(need, data.size() - pos);
        m_hexPending.append(data.constData() + pos, take);
        pos += take;

        const QString formatted = buildHexDumpLine(m_hexOffset, m_hexPending);
        if (m_hexActiveRingOffset >= 0 && m_hexActiveRingOffset < m_size)
        {
            const int idx = (m_head + m_hexActiveRingOffset) % m_capacity;
            m_ring[idx].text = formatted;
            m_ring[idx].spans.clear();
            m_ring[idx].spans.push_back({0, static_cast<int>(formatted.size()), -1, false});
            refreshTailFilterState();
        }
        else
        {
            LogLine line;
            line.seqId = m_nextSeqId++;
            line.timestampMs = timestampMs;
            line.text = formatted;
            line.spans.push_back({0, static_cast<int>(formatted.size()), -1, false});
            pushCompletedLine(std::move(line));
            m_hexActiveRingOffset = m_size - 1;
        }

        if (m_hexPending.size() == 16)
        {
            m_hexOffset += 16;
            m_hexPending.clear();
            m_hexActiveRingOffset = -1;
        }
    }
}

void SerialLogBuffer::appendTextChunk(const QString &chunk, qint64 timestampMs)
{
    for (QChar ch : chunk)
    {
        if (m_ansiState != AnsiState::Normal)
        {
            handleAnsiEscapeChar(ch);
            continue;
        }

        const ushort u = ch.unicode();
        if (u == 0x1BU)
        {
            m_ansiState = AnsiState::Esc;
            m_ansiParams.clear();
            continue;
        }
        if (u == '\n' || u == '\r' || u == '\b' || u == '\t')
        {
            handleControlChar(ch, timestampMs);
            continue;
        }
        if (u < 0x20U && u != '\t')
        {
            continue;
        }
        appendStyledChar(ch, timestampMs);
    }
}

void SerialLogBuffer::ensureActiveLine(qint64 timestampMs)
{
    if (!m_hasActiveLine)
    {
        m_hasActiveLine = true;
        m_activeLine = LogLine{};
        m_activeLine.seqId = m_nextSeqId++;
        m_activeLine.timestampMs = timestampMs;
        m_activeCursor = 0;
        m_activeLineCommittedToRing = false;
        commitPendingPartialLine();
    }
}

void SerialLogBuffer::commitPendingPartialLine()
{
    if (!m_hasActiveLine)
    {
        return;
    }
    if (!m_activeLineCommittedToRing)
    {
        pushCompletedLine(m_activeLine);
        m_activeLineCommittedToRing = true;
    }
    else if (m_size > 0)
    {
        const int tailIdx = (m_head + m_size - 1) % m_capacity;
        m_ring[tailIdx] = m_activeLine;
        refreshTailFilterState();
    }
}

void SerialLogBuffer::pushCompletedLine(LogLine line)
{
    if (m_size < m_capacity)
    {
        const int idx = (m_head + m_size) % m_capacity;
        m_ring[idx] = std::move(line);
        const int offset = m_size;
        ++m_size;
        if (isIndexFiltered() && matchesFilter(m_ring[idx]))
        {
            m_filteredOffsets.push_back(offset);
        }
    }
    else
    {
        const int overwriteIdx = m_head;
        m_ring[overwriteIdx] = std::move(line);
        m_head = (m_head + 1) % m_capacity;
        if (m_hexActiveRingOffset > 0)
        {
            --m_hexActiveRingOffset;
        }
        else if (m_hexActiveRingOffset == 0)
        {
            m_hexActiveRingOffset = -1;
        }

        if (isIndexFiltered())
        {
            if (!m_filteredOffsets.isEmpty() && m_filteredOffsets.first() == 0)
            {
                m_filteredOffsets.removeFirst();
            }
            for (int &off : m_filteredOffsets)
            {
                --off;
            }
            if (matchesFilter(m_ring[overwriteIdx]))
            {
                m_filteredOffsets.push_back(m_size - 1);
            }
        }
    }
}

void SerialLogBuffer::refreshTailFilterState()
{
    if (!isIndexFiltered() || m_size <= 0)
    {
        return;
    }
    const int tailOffset = m_size - 1;
    const int tailIdx = (m_head + tailOffset) % m_capacity;
    const bool matched = matchesFilter(m_ring[tailIdx]);
    const bool alreadyIn = (!m_filteredOffsets.isEmpty() && m_filteredOffsets.last() == tailOffset);
    if (matched && !alreadyIn)
    {
        m_filteredOffsets.push_back(tailOffset);
    }
    else if (!matched && alreadyIn)
    {
        m_filteredOffsets.removeLast();
    }
}

void SerialLogBuffer::handleControlChar(QChar ch, qint64 timestampMs)
{
    const ushort u = ch.unicode();
    if (u == '\r')
    {
        if (m_hasActiveLine)
        {
            m_activeCursor = 0;
        }
        return;
    }
    if (u == '\n')
    {
        if (!m_hasActiveLine)
        {
            LogLine emptyLine;
            emptyLine.seqId = m_nextSeqId++;
            emptyLine.timestampMs = timestampMs;
            pushCompletedLine(std::move(emptyLine));
        }
        else
        {
            commitPendingPartialLine();
            m_hasActiveLine = false;
            m_activeLine = LogLine{};
            m_activeCursor = 0;
            m_activeLineCommittedToRing = false;
        }
        return;
    }
    if (u == '\b')
    {
        if (m_hasActiveLine && m_activeCursor > 0)
        {
            --m_activeCursor;
        }
        return;
    }
    if (u == '\t')
    {
        const int spaces = 4 - (m_activeCursor % 4);
        for (int i = 0; i < spaces; ++i)
        {
            appendStyledChar(QLatin1Char(' '), timestampMs);
        }
    }
}

void SerialLogBuffer::appendStyledChar(QChar ch, qint64 timestampMs)
{
    ensureActiveLine(timestampMs);

    if (m_activeCursor >= m_activeLine.text.size())
    {
        const int insertPos = m_activeLine.text.size();
        m_activeLine.text.append(ch);
        if (!m_activeLine.spans.isEmpty())
        {
            TextSpan &last = m_activeLine.spans.last();
            if (last.start + last.length == insertPos && last.fgIndex == m_curFg &&
                last.bold == m_curBold)
            {
                ++last.length;
            }
            else
            {
                m_activeLine.spans.push_back({insertPos, 1, m_curFg, m_curBold});
            }
        }
        else
        {
            m_activeLine.spans.push_back({0, 1, m_curFg, m_curBold});
        }
    }
    else
    {
        // Overwrite existing character from CR
        m_activeLine.text[m_activeCursor] = ch;
        // Keep simple styling by trimming spans cleanly on overwrite
        m_activeLine.spans.clear();
        m_activeLine.spans.push_back(
            {0, static_cast<int>(m_activeLine.text.size()), m_curFg, m_curBold});
    }
    ++m_activeCursor;
    commitPendingPartialLine();
}

void SerialLogBuffer::handleAnsiEscapeChar(QChar ch)
{
    const ushort u = ch.unicode();
    switch (m_ansiState)
    {
    case AnsiState::Esc:
        if (u == '[')
        {
            m_ansiState = AnsiState::Csi;
            m_ansiParams.clear();
        }
        else if (u == ']')
        {
            m_ansiState = AnsiState::Osc;
            m_ansiParams.clear();
        }
        else
        {
            m_ansiState = AnsiState::Normal;
        }
        break;
    case AnsiState::Csi:
        if (u >= 0x40U && u <= 0x7EU)
        {
            if (u == 'm')
            {
                applySgrParams(m_ansiParams);
            }
            m_ansiState = AnsiState::Normal;
            m_ansiParams.clear();
        }
        else if (m_ansiParams.size() < 64)
        {
            m_ansiParams.append(ch);
        }
        break;
    case AnsiState::Osc:
        if (u == 0x07U)
        {
            m_ansiState = AnsiState::Normal;
        }
        else if (u == 0x1BU)
        {
            m_ansiState = AnsiState::OscEsc;
        }
        break;
    case AnsiState::OscEsc:
        if (u == '\\')
        {
            m_ansiState = AnsiState::Normal;
        }
        else
        {
            m_ansiState = AnsiState::Osc;
        }
        break;
    case AnsiState::Normal:
        break;
    }
}

void SerialLogBuffer::applySgrParams(const QString &paramStr)
{
    if (paramStr.isEmpty())
    {
        m_curFg = -1;
        m_curBold = false;
        return;
    }
    const QStringList parts = paramStr.split(QLatin1Char(';'), Qt::KeepEmptyParts);
    for (int i = 0; i < parts.size(); ++i)
    {
        bool ok = false;
        const int code = parts.at(i).isEmpty() ? 0 : parts.at(i).toInt(&ok);
        if (!ok)
        {
            continue;
        }
        if (code == 0)
        {
            m_curFg = -1;
            m_curBold = false;
        }
        else if (code == 1)
        {
            m_curBold = true;
        }
        else if (code == 22)
        {
            m_curBold = false;
        }
        else if (code == 39)
        {
            m_curFg = -1;
        }
        else if (code >= 30 && code <= 37)
        {
            m_curFg = static_cast<int8_t>(code - 30);
        }
        else if (code >= 90 && code <= 97)
        {
            m_curFg = static_cast<int8_t>(8 + (code - 90));
        }
        else if (code == 38 && i + 1 < parts.size())
        {
            const int sub = parts.at(i + 1).toInt();
            if (sub == 5 && i + 2 < parts.size())
            {
                const int idx = parts.at(i + 2).toInt();
                m_curFg = static_cast<int8_t>((idx >= 0 && idx < 16) ? idx : -1);
                i += 2;
            }
            else if (sub == 2 && i + 4 < parts.size())
            {
                i += 4;
            }
        }
    }
}

void SerialLogBuffer::setFilter(const QString &keyword, bool caseSensitive)
{
    if (m_filterKeyword == keyword && m_filterCaseSensitive == caseSensitive)
    {
        return;
    }
    m_filterKeyword = keyword;
    m_filterCaseSensitive = caseSensitive;
    rebuildFilter();
}

void SerialLogBuffer::rebuildFilter()
{
    m_filteredOffsets.clear();
    if (!isIndexFiltered())
    {
        return;
    }
    m_filteredOffsets.reserve(qMin(m_size, 4096));
    for (int offset = 0; offset < m_size; ++offset)
    {
        const int idx = (m_head + offset) % m_capacity;
        if (matchesFilter(m_ring[idx]))
        {
            m_filteredOffsets.push_back(offset);
        }
    }
}

bool SerialLogBuffer::matchesFilter(const LogLine &line) const
{
    if (!m_showTx && line.direction == LogDirection::Tx)
    {
        return false;
    }
    if (m_filterKeyword.isEmpty())
    {
        return true;
    }
    return line.text.contains(
        m_filterKeyword, m_filterCaseSensitive ? Qt::CaseSensitive : Qt::CaseInsensitive);
}

int SerialLogBuffer::visibleLineCount() const
{
    return !isIndexFiltered() ? m_size : m_filteredOffsets.size();
}

const SerialLogBuffer::LogLine &SerialLogBuffer::visibleLineAt(int visibleRow) const
{
    if (visibleRow < 0)
    {
        return emptyLogLine();
    }
    if (!isIndexFiltered())
    {
        return rawLineAt(visibleRow);
    }
    if (visibleRow >= m_filteredOffsets.size())
    {
        return emptyLogLine();
    }
    return rawLineAt(m_filteredOffsets.at(visibleRow));
}

const SerialLogBuffer::LogLine &SerialLogBuffer::rawLineAt(int logicalRow) const
{
    if (logicalRow < 0 || logicalRow >= m_size)
    {
        return emptyLogLine();
    }
    const int idx = (m_head + logicalRow) % m_capacity;
    return m_ring.at(idx);
}

QString SerialLogBuffer::formatTimestamp(qint64 timestampMs) const
{
    if (timestampMs <= 0)
    {
        return QString();
    }
    const QDateTime dt = QDateTime::fromMSecsSinceEpoch(timestampMs);
    return QStringLiteral("[%1] ").arg(dt.toString(QStringLiteral("HH:mm:ss.zzz")));
}

QString SerialLogBuffer::exportToText(bool includeTimestamp, bool filteredOnly) const
{
    const int count = filteredOnly ? visibleLineCount() : totalLineCount();
    QString out;
    out.reserve(count * 64);
    for (int i = 0; i < count; ++i)
    {
        const LogLine &line = filteredOnly ? visibleLineAt(i) : rawLineAt(i);
        if (includeTimestamp)
        {
            out += formatTimestamp(line.timestampMs);
        }
        out += (line.direction == LogDirection::Tx) ? QStringLiteral("[TX] ") : QStringLiteral("[RX] ");
        out += line.text;
        out += QLatin1Char('\n');
    }
    return out;
}

bool SerialLogBuffer::saveToFile(const QString &filePath, bool includeTimestamp, bool filteredOnly,
                                 QString *errorOut) const
{
    QSaveFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text))
    {
        if (errorOut)
        {
            *errorOut = file.errorString();
        }
        return false;
    }

    const int count = filteredOnly ? visibleLineCount() : totalLineCount();
    for (int i = 0; i < count; ++i)
    {
        const LogLine &line = filteredOnly ? visibleLineAt(i) : rawLineAt(i);
        QString row;
        if (includeTimestamp)
        {
            row += formatTimestamp(line.timestampMs);
        }
        row += (line.direction == LogDirection::Tx) ? QStringLiteral("[TX] ") : QStringLiteral("[RX] ");
        row += line.text;
        row += QLatin1Char('\n');
        const QByteArray utf8 = row.toUtf8();
        if (file.write(utf8) != utf8.size())
        {
            if (errorOut)
            {
                *errorOut = file.errorString();
            }
            return false;
        }
    }

    if (!file.commit())
    {
        if (errorOut)
        {
            *errorOut = file.errorString();
        }
        return false;
    }
    return true;
}

} // namespace CherryLink
