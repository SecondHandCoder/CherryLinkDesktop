#include "modules/flash/HexDocument.h"

#include "protocol/ProgrammerProtocol.h"

#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <algorithm>
#include <cstring>

namespace CherryLink
{
namespace
{

#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
using ByteIndex = qsizetype;
#else
using ByteIndex = int;
#endif

struct HexSegment
{
    uint32_t address = 0;
    QByteArray data;
};

bool isIntelHexSuffix(const QString &suffix)
{
    return suffix.compare(QStringLiteral("hex"), Qt::CaseInsensitive) == 0 ||
           suffix.compare(QStringLiteral("ihex"), Qt::CaseInsensitive) == 0 ||
           suffix.compare(QStringLiteral("ihx"), Qt::CaseInsensitive) == 0;
}

bool isSrecSuffix(const QString &suffix)
{
    return suffix.compare(QStringLiteral("srec"), Qt::CaseInsensitive) == 0 ||
           suffix.compare(QStringLiteral("s19"), Qt::CaseInsensitive) == 0 ||
           suffix.compare(QStringLiteral("s28"), Qt::CaseInsensitive) == 0 ||
           suffix.compare(QStringLiteral("s37"), Qt::CaseInsensitive) == 0 ||
           suffix.compare(QStringLiteral("mot"), Qt::CaseInsensitive) == 0 ||
           suffix.compare(QStringLiteral("s1"), Qt::CaseInsensitive) == 0 ||
           suffix.compare(QStringLiteral("s2"), Qt::CaseInsensitive) == 0 ||
           suffix.compare(QStringLiteral("s3"), Qt::CaseInsensitive) == 0 ||
           suffix.compare(QStringLiteral("sx"), Qt::CaseInsensitive) == 0;
}

QByteArray stripUtf8Bom(const QByteArray &raw)
{
    if (raw.size() >= 3 && static_cast<uint8_t>(raw[0]) == 0xEFU &&
        static_cast<uint8_t>(raw[1]) == 0xBBU && static_cast<uint8_t>(raw[2]) == 0xBFU)
    {
        return raw.mid(3);
    }
    return raw;
}

bool looksLikeSrec(const QByteArray &raw)
{
    const QByteArray stripped = stripUtf8Bom(raw);
    const QList<QByteArray> lines = stripped.split('\n');
    QByteArray firstLine;
    for (const QByteArray &l : lines)
    {
        const QByteArray t = l.trimmed();
        if (!t.isEmpty())
        {
            firstLine = t;
            break;
        }
    }
    if (firstLine.size() < 10 || (firstLine.size() % 2) != 0)
    {
        return false;
    }
    if (firstLine[0] != 'S' || firstLine[1] < '0' || firstLine[1] > '9')
    {
        return false;
    }
    for (int i = 2; i < firstLine.size(); ++i)
    {
        const char ch = firstLine[i];
        const bool isHex =
            (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f') || (ch >= 'A' && ch <= 'F');
        if (!isHex)
        {
            return false;
        }
    }
    const QByteArray rec = QByteArray::fromHex(firstLine.mid(2));
    if (rec.size() < 4)
    {
        return false;
    }
    const uint8_t count = static_cast<uint8_t>(rec[0]);
    if (count < 3U || static_cast<int>(count) != rec.size() - 1)
    {
        return false;
    }
    uint8_t sum = 0U;
    for (int i = 0; i < rec.size(); ++i)
    {
        sum = static_cast<uint8_t>(sum + static_cast<uint8_t>(rec[i]));
    }
    return sum == 0xFFU;
}

bool materializeSegments(const QVector<HexSegment> &segments, uint32_t padToSize,
                         QByteArray &outBytes, QString *errorOut, uint32_t *baseAddressOut)
{
    uint32_t minAddr = 0U;
    uint64_t maxEnd = 0ULL;
    if (!segments.isEmpty())
    {
        minAddr = segments.first().address;
        for (const HexSegment &seg : segments)
        {
            minAddr = qMin(minAddr, seg.address);
            maxEnd = qMax(maxEnd, static_cast<uint64_t>(seg.address) + seg.data.size());
        }
    }

    const uint32_t origin = (baseAddressOut && !segments.isEmpty()) ? minAddr : 0U;
    if (baseAddressOut)
    {
        *baseAddressOut = origin;
    }

    const uint64_t relMaxEnd = (maxEnd >= origin) ? (maxEnd - origin) : 0ULL;
    const uint64_t finalSize = qMax<uint64_t>(relMaxEnd, padToSize);
    if (finalSize > 64ULL * 1024ULL * 1024ULL)
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("Address range exceeds 64 MB limit");
        }
        return false;
    }

    outBytes.fill(static_cast<char>(0xFF), static_cast<ByteIndex>(finalSize));
    for (const HexSegment &seg : segments)
    {
        if (seg.address < origin)
        {
            continue;
        }
        const uint64_t relOff = static_cast<uint64_t>(seg.address - origin);
        if (relOff + static_cast<uint64_t>(seg.data.size()) <= finalSize)
        {
            std::memcpy(outBytes.data() + relOff, seg.data.constData(),
                        static_cast<size_t>(seg.data.size()));
        }
    }
    return true;
}

bool parseIntelHex(const QByteArray &raw, QByteArray &outBytes, uint32_t padToSize,
                   QString *errorOut, uint32_t *baseAddressOut)
{
    QVector<HexSegment> segments;
    uint32_t upperLinear = 0;
    uint32_t upperSeg = 0;
    bool eofSeen = false;

    const QList<QByteArray> lines = stripUtf8Bom(raw).split('\n');
    for (int lineIdx = 0; lineIdx < lines.size(); ++lineIdx)
    {
        const QByteArray line = lines.at(lineIdx).trimmed();
        if (line.isEmpty())
        {
            continue;
        }
        if (!line.startsWith(':'))
        {
            if (errorOut)
            {
                *errorOut = QStringLiteral("Invalid Intel HEX line %1 (missing ':')").arg(lineIdx + 1);
            }
            return false;
        }
        const QByteArray rec = QByteArray::fromHex(line.mid(1));
        if (rec.size() < 5)
        {
            if (errorOut)
            {
                *errorOut = QStringLiteral("Truncated Intel HEX record at line %1").arg(lineIdx + 1);
            }
            return false;
        }

        const uint8_t count = static_cast<uint8_t>(rec[0]);
        if (rec.size() != 5 + count)
        {
            if (errorOut)
            {
                *errorOut = QStringLiteral("Intel HEX length mismatch at line %1").arg(lineIdx + 1);
            }
            return false;
        }

        uint8_t sum = 0;
        for (int i = 0; i < rec.size(); ++i)
        {
            sum = static_cast<uint8_t>(sum + static_cast<uint8_t>(rec[i]));
        }
        if (sum != 0U)
        {
            if (errorOut)
            {
                *errorOut = QStringLiteral("Intel HEX checksum mismatch at line %1").arg(lineIdx + 1);
            }
            return false;
        }

        const uint16_t offset = static_cast<uint16_t>((static_cast<uint8_t>(rec[1]) << 8) |
                                                      static_cast<uint8_t>(rec[2]));
        const uint8_t recType = static_cast<uint8_t>(rec[3]);
        const QByteArray payload = rec.mid(4, count);

        if (recType == 0x00U)
        {
            const uint32_t absAddr = upperLinear + upperSeg + offset;
            segments.push_back({absAddr, payload});
        }
        else if (recType == 0x01U)
        {
            eofSeen = true;
            break;
        }
        else if (recType == 0x02U && payload.size() == 2)
        {
            upperSeg = (static_cast<uint32_t>(static_cast<uint8_t>(payload[0])) << 8 |
                        static_cast<uint8_t>(payload[1]))
                       << 4;
            upperLinear = 0;
        }
        else if (recType == 0x04U && payload.size() == 2)
        {
            upperLinear = (static_cast<uint32_t>(static_cast<uint8_t>(payload[0])) << 8 |
                           static_cast<uint8_t>(payload[1]))
                          << 16;
            upperSeg = 0;
        }
    }

    if (!eofSeen && segments.isEmpty())
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("No data records found in Intel HEX file");
        }
        return false;
    }

    return materializeSegments(segments, padToSize, outBytes, errorOut, baseAddressOut);
}

bool parseSrec(const QByteArray &raw, QByteArray &outBytes, uint32_t padToSize,
               QString *errorOut, uint32_t *baseAddressOut)
{
    QVector<HexSegment> segments;
    const QList<QByteArray> lines = stripUtf8Bom(raw).split('\n');
    for (int lineIdx = 0; lineIdx < lines.size(); ++lineIdx)
    {
        const int lineNo = lineIdx + 1;
        const QByteArray line = lines.at(lineIdx).trimmed();
        if (line.isEmpty())
        {
            continue;
        }
        if (line.size() < 4 || line[0] != 'S' || line[1] < '0' || line[1] > '9')
        {
            if (errorOut)
            {
                *errorOut = QStringLiteral("Invalid SREC line %1 (expected 'S0'..'S9')").arg(lineNo);
            }
            return false;
        }
        const char recType = line[1];
        const QByteArray hexPart = line.mid(2);
        if ((hexPart.size() % 2) != 0)
        {
            if (errorOut)
            {
                *errorOut = QStringLiteral("SREC odd hex character count at line %1").arg(lineNo);
            }
            return false;
        }
        for (char ch : hexPart)
        {
            const bool isHex = (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f') ||
                               (ch >= 'A' && ch <= 'F');
            if (!isHex)
            {
                if (errorOut)
                {
                    *errorOut = QStringLiteral("Invalid SREC hex digit at line %1").arg(lineNo);
                }
                return false;
            }
        }
        const QByteArray rec = QByteArray::fromHex(hexPart);
        if (rec.size() < 4)
        {
            if (errorOut)
            {
                *errorOut = QStringLiteral("Truncated SREC record at line %1").arg(lineNo);
            }
            return false;
        }
        const uint8_t count = static_cast<uint8_t>(rec[0]);
        if (static_cast<int>(count) != rec.size() - 1)
        {
            if (errorOut)
            {
                *errorOut = QStringLiteral("SREC byte count mismatch at line %1").arg(lineNo);
            }
            return false;
        }
        uint8_t sum = 0U;
        for (int i = 0; i < rec.size(); ++i)
        {
            sum = static_cast<uint8_t>(sum + static_cast<uint8_t>(rec[i]));
        }
        if (sum != 0xFFU)
        {
            if (errorOut)
            {
                *errorOut = QStringLiteral("SREC checksum mismatch at line %1").arg(lineNo);
            }
            return false;
        }

        if (recType == '0')
        {
            if (count < 3U)
            {
                if (errorOut)
                {
                    *errorOut = QStringLiteral("Invalid S0 header record at line %1").arg(lineNo);
                }
                return false;
            }
        }
        else if (recType == '1' || recType == '2' || recType == '3')
        {
            const int addrBytes = (recType == '1') ? 2 : (recType == '2' ? 3 : 4);
            if (static_cast<int>(count) < addrBytes + 1)
            {
                if (errorOut)
                {
                    *errorOut = QStringLiteral("Truncated S%1 address at line %2").arg(recType).arg(lineNo);
                }
                return false;
            }
            uint32_t addr = 0U;
            for (int i = 0; i < addrBytes; ++i)
            {
                addr = (addr << 8) | static_cast<uint8_t>(rec[1 + i]);
            }
            const int dataLen = rec.size() - 1 - (1 + addrBytes);
            if (dataLen > 0)
            {
                segments.push_back({addr, rec.mid(1 + addrBytes, dataLen)});
            }
        }
        else if (recType == '5' || recType == '6')
        {
            continue;
        }
        else if (recType == '7' || recType == '8' || recType == '9')
        {
            break;
        }
        else
        {
            if (errorOut)
            {
                *errorOut = QStringLiteral("Unsupported SREC type 'S%1' at line %2").arg(recType).arg(lineNo);
            }
            return false;
        }
    }

    if (segments.isEmpty())
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("No data records found in SREC file");
        }
        return false;
    }

    return materializeSegments(segments, padToSize, outBytes, errorOut, baseAddressOut);
}

QByteArray formatSrecRecord(char type, uint32_t addr, int addrBytes, const uint8_t *data, int dataLen)
{
    const uint8_t count = static_cast<uint8_t>(addrBytes + dataLen + 1);
    QByteArray raw;
    raw.reserve(1 + addrBytes + dataLen + 1);
    raw.append(static_cast<char>(count));
    for (int shift = (addrBytes - 1) * 8; shift >= 0; shift -= 8)
    {
        raw.append(static_cast<char>((addr >> shift) & 0xFFU));
    }
    for (int i = 0; i < dataLen; ++i)
    {
        raw.append(static_cast<char>(data[i]));
    }

    uint8_t sum = 0U;
    for (char c : raw)
    {
        sum = static_cast<uint8_t>(sum + static_cast<uint8_t>(c));
    }
    raw.append(static_cast<char>((~sum) & 0xFFU));

    QByteArray line;
    line.reserve(2 + raw.size() * 2 + 2);
    line.append('S');
    line.append(type);
    line.append(raw.toHex().toUpper());
    line.append("\r\n");
    return line;
}

QByteArray formatHexRecord(uint16_t addr, uint8_t recType, const uint8_t *data, int len)
{
    QByteArray raw;
    raw.reserve(5 + len);
    raw.append(static_cast<char>(len & 0xFF));
    raw.append(static_cast<char>((addr >> 8) & 0xFF));
    raw.append(static_cast<char>(addr & 0xFF));
    raw.append(static_cast<char>(recType));
    for (int i = 0; i < len; ++i)
    {
        raw.append(static_cast<char>(data[i]));
    }

    uint8_t sum = 0;
    for (char c : raw)
    {
        sum = static_cast<uint8_t>(sum + static_cast<uint8_t>(c));
    }
    raw.append(static_cast<char>((~sum + 1U) & 0xFFU));
    return QByteArrayLiteral(":") + raw.toHex().toUpper() + QByteArrayLiteral("\r\n");
}

} // namespace

void HexDocument::resizeAndFill(uint32_t size, uint8_t fillByte)
{
    m_data.fill(static_cast<char>(fillByte), static_cast<ByteIndex>(size));
    clearModified();
}

void HexDocument::setData(const QByteArray &data)
{
    m_data = data;
    clearModified();
}

void HexDocument::fillAll(uint8_t fillByte)
{
    m_data.fill(static_cast<char>(fillByte), m_data.size());
    clearModified();
}

uint8_t HexDocument::byteAt(uint32_t offset) const
{
    if (offset >= size())
    {
        return 0xFFU;
    }
    return static_cast<uint8_t>(m_data[static_cast<ByteIndex>(offset)]);
}

void HexDocument::updateDirtyState(uint32_t offset, uint8_t oldVal, uint8_t newVal)
{
    if (!m_originalBytes.contains(offset))
    {
        if (newVal != oldVal)
        {
            m_originalBytes.insert(offset, oldVal);
        }
    }
    else if (m_originalBytes.value(offset) == newVal)
    {
        m_originalBytes.remove(offset);
    }
}

bool HexDocument::setByte(uint32_t offset, uint8_t value)
{
    if (offset >= size())
    {
        return false;
    }
    const uint8_t oldVal = static_cast<uint8_t>(m_data[static_cast<ByteIndex>(offset)]);
    if (oldVal == value)
    {
        return false;
    }

    m_data[static_cast<ByteIndex>(offset)] = static_cast<char>(value);
    updateDirtyState(offset, oldVal, value);
    m_undoStack.push_back({offset, oldVal, value});
    m_redoStack.clear();
    return true;
}

uint32_t HexDocument::fillRange(uint32_t startOffset, uint32_t length, uint8_t value)
{
    if (m_data.isEmpty() || startOffset >= size() || length == 0U)
    {
        return 0U;
    }
    const uint32_t endExclusive = qMin<uint32_t>(size(), startOffset + length);
    uint32_t changed = 0U;
    for (uint32_t off = startOffset; off < endExclusive; ++off)
    {
        if (setByte(off, value))
        {
            ++changed;
        }
    }
    return changed;
}

void HexDocument::revertAllModifications()
{
    for (auto it = m_originalBytes.constBegin(); it != m_originalBytes.constEnd(); ++it)
    {
        const uint32_t off = it.key();
        if (off < size())
        {
            m_data[static_cast<ByteIndex>(off)] = static_cast<char>(it.value());
        }
    }
    clearModified();
}

void HexDocument::clearModified()
{
    m_originalBytes.clear();
    m_undoStack.clear();
    m_redoStack.clear();
}

std::optional<uint32_t> HexDocument::undo()
{
    if (m_undoStack.isEmpty())
    {
        return std::nullopt;
    }
    const EditOp op = m_undoStack.takeLast();
    if (op.offset < size())
    {
        const uint8_t cur = static_cast<uint8_t>(m_data[static_cast<ByteIndex>(op.offset)]);
        m_data[static_cast<ByteIndex>(op.offset)] = static_cast<char>(op.oldVal);
        updateDirtyState(op.offset, cur, op.oldVal);
        m_redoStack.push_back(op);
        return op.offset;
    }
    return std::nullopt;
}

std::optional<uint32_t> HexDocument::redo()
{
    if (m_redoStack.isEmpty())
    {
        return std::nullopt;
    }
    const EditOp op = m_redoStack.takeLast();
    if (op.offset < size())
    {
        const uint8_t cur = static_cast<uint8_t>(m_data[static_cast<ByteIndex>(op.offset)]);
        m_data[static_cast<ByteIndex>(op.offset)] = static_cast<char>(op.newVal);
        updateDirtyState(op.offset, cur, op.newVal);
        m_undoStack.push_back(op);
        return op.offset;
    }
    return std::nullopt;
}

bool HexDocument::loadFromFile(const QString &filePath, uint32_t padToSize, QString *errorOut,
                               uint32_t *baseAddressOut)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly))
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("Cannot open %1: %2").arg(filePath, file.errorString());
        }
        return false;
    }

    const QByteArray raw = file.readAll();
    const QString suffix = QFileInfo(filePath).suffix();
    const QByteArray stripped = stripUtf8Bom(raw);
    const bool looksLikeHex = isIntelHexSuffix(suffix) || stripped.trimmed().startsWith(':');
    const bool looksLikeSrecFmt =
        !looksLikeHex && (isSrecSuffix(suffix) || looksLikeSrec(raw));

    QByteArray loaded;
    if (looksLikeHex)
    {
        if (!parseIntelHex(raw, loaded, padToSize, errorOut, baseAddressOut))
        {
            return false;
        }
    }
    else if (looksLikeSrecFmt)
    {
        if (!parseSrec(raw, loaded, padToSize, errorOut, baseAddressOut))
        {
            return false;
        }
    }
    else
    {
        if (baseAddressOut)
        {
            *baseAddressOut = 0U;
        }
        loaded = raw;
        if (padToSize > 0U && static_cast<uint32_t>(loaded.size()) < padToSize)
        {
            const ByteIndex oldSz = loaded.size();
            loaded.resize(static_cast<ByteIndex>(padToSize));
            std::memset(loaded.data() + oldSz, 0xFF,
                        static_cast<size_t>(padToSize - static_cast<uint32_t>(oldSz)));
        }
    }

    m_data = std::move(loaded);
    clearModified();
    return true;
}

bool HexDocument::saveToFile(const QString &filePath, QString *errorOut,
                             uint32_t baseAddress) const
{
    QSaveFile file(filePath);
    if (!file.open(QIODevice::WriteOnly))
    {
        if (errorOut)
        {
            *errorOut = file.errorString();
        }
        return false;
    }

    const QString suffix = QFileInfo(filePath).suffix();
    const bool writeHex = isIntelHexSuffix(suffix);
    const bool writeSrec = !writeHex && isSrecSuffix(suffix);

    if (writeHex)
    {
        const uint32_t total = size();
        uint16_t curExt = 0xFFFFU;
        for (uint32_t off = 0U; off < total; off += 16U)
        {
            const int len = static_cast<int>(qMin<uint32_t>(16U, total - off));
            const uint8_t *ptr = reinterpret_cast<const uint8_t *>(m_data.constData() + off);

            // Skip all-0xFF erased rows to keep 32MB HEX export compact and fast
            bool allFf = true;
            for (int i = 0; i < len; ++i)
            {
                if (ptr[i] != 0xFFU)
                {
                    allFf = false;
                    break;
                }
            }
            if (allFf)
            {
                continue;
            }

            const uint32_t absOff = baseAddress + off;
            const uint16_t ext = static_cast<uint16_t>(absOff >> 16);
            if (ext != curExt)
            {
                curExt = ext;
                const uint8_t extBytes[2] = {static_cast<uint8_t>((ext >> 8) & 0xFFU),
                                             static_cast<uint8_t>(ext & 0xFFU)};
                const QByteArray extRec = formatHexRecord(0x0000U, 0x04U, extBytes, 2);
                if (file.write(extRec) != extRec.size())
                {
                    if (errorOut)
                    {
                        *errorOut = file.errorString();
                    }
                    return false;
                }
            }

            const QByteArray rec =
                formatHexRecord(static_cast<uint16_t>(absOff & 0xFFFFU), 0x00U, ptr, len);
            if (file.write(rec) != rec.size())
            {
                if (errorOut)
                {
                    *errorOut = file.errorString();
                }
                return false;
            }
        }
        const QByteArray eofRec = formatHexRecord(0x0000U, 0x01U, nullptr, 0);
        if (file.write(eofRec) != eofRec.size())
        {
            if (errorOut)
            {
                *errorOut = file.errorString();
            }
            return false;
        }
    }
    else if (writeSrec)
    {
        const uint32_t total = size();
        const uint64_t maxAddr = (total > 0U)
                                     ? (static_cast<uint64_t>(baseAddress) + total - 1ULL)
                                     : static_cast<uint64_t>(baseAddress);
        int addrBytes = 2;
        char dataType = '1';
        char endType = '9';
        if (maxAddr > 0xFFFFFFULL ||
            suffix.compare(QStringLiteral("s37"), Qt::CaseInsensitive) == 0 ||
            suffix.compare(QStringLiteral("s3"), Qt::CaseInsensitive) == 0)
        {
            addrBytes = 4;
            dataType = '3';
            endType = '7';
        }
        else if (maxAddr > 0xFFFFULL ||
                 suffix.compare(QStringLiteral("s28"), Qt::CaseInsensitive) == 0 ||
                 suffix.compare(QStringLiteral("s2"), Qt::CaseInsensitive) == 0)
        {
            addrBytes = 3;
            dataType = '2';
            endType = '8';
        }

        QByteArray hdrName = QFileInfo(filePath).fileName().toLatin1().left(32);
        if (hdrName.isEmpty())
        {
            hdrName = QByteArrayLiteral("CherryLink");
        }
        const QByteArray s0Rec = formatSrecRecord(
            '0', 0x0000U, 2, reinterpret_cast<const uint8_t *>(hdrName.constData()), hdrName.size());
        if (file.write(s0Rec) != s0Rec.size())
        {
            if (errorOut)
            {
                *errorOut = file.errorString();
            }
            return false;
        }

        for (uint32_t off = 0U; off < total; off += 16U)
        {
            const int len = static_cast<int>(qMin<uint32_t>(16U, total - off));
            const uint8_t *ptr = reinterpret_cast<const uint8_t *>(m_data.constData() + off);

            // Skip all-0xFF erased rows to keep 32MB SREC export compact and fast
            bool allFf = true;
            for (int i = 0; i < len; ++i)
            {
                if (ptr[i] != 0xFFU)
                {
                    allFf = false;
                    break;
                }
            }
            if (allFf)
            {
                continue;
            }

            const QByteArray rec = formatSrecRecord(dataType, baseAddress + off, addrBytes, ptr, len);
            if (file.write(rec) != rec.size())
            {
                if (errorOut)
                {
                    *errorOut = file.errorString();
                }
                return false;
            }
        }

        const QByteArray endRec = formatSrecRecord(endType, baseAddress, addrBytes, nullptr, 0);
        if (file.write(endRec) != endRec.size())
        {
            if (errorOut)
            {
                *errorOut = file.errorString();
            }
            return false;
        }
    }
    else
    {
        if (file.write(m_data) != m_data.size())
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

std::optional<uint32_t> HexDocument::findBytes(const QByteArray &pattern,
                                               uint32_t startOffset) const
{
    if (pattern.isEmpty() || m_data.isEmpty() || startOffset >= size())
    {
        return std::nullopt;
    }
    const ByteIndex idx = m_data.indexOf(pattern, static_cast<ByteIndex>(startOffset));
    if (idx >= 0)
    {
        return static_cast<uint32_t>(idx);
    }
    return std::nullopt;
}

std::optional<uint32_t> HexDocument::findAscii(const QString &text, uint32_t startOffset,
                                               bool caseSensitive) const
{
    if (text.isEmpty() || m_data.isEmpty() || startOffset >= size())
    {
        return std::nullopt;
    }
    const QByteArray needle = text.toUtf8();
    if (caseSensitive)
    {
        return findBytes(needle, startOffset);
    }

    const QByteArray lowerNeedle = text.toLower().toUtf8();
    const uint32_t nLen = static_cast<uint32_t>(lowerNeedle.size());
    const uint32_t total = size();
    if (nLen == 0U || nLen > total)
    {
        return std::nullopt;
    }

    auto fold = [](uint8_t c) -> uint8_t {
        return (c >= 'A' && c <= 'Z') ? static_cast<uint8_t>(c + ('a' - 'A')) : c;
    };

    for (uint32_t pos = startOffset; pos + nLen <= total; ++pos)
    {
        bool match = true;
        for (uint32_t j = 0U; j < nLen; ++j)
        {
            if (fold(static_cast<uint8_t>(m_data[static_cast<ByteIndex>(pos + j)])) !=
                static_cast<uint8_t>(lowerNeedle[static_cast<ByteIndex>(j)]))
            {
                match = false;
                break;
            }
        }
        if (match)
        {
            return pos;
        }
    }
    return std::nullopt;
}

uint32_t HexDocument::calcCrc32() const
{
    return ProgrammerProtocol::calcIeeeCrc32(
        reinterpret_cast<const uint8_t *>(m_data.constData()),
        static_cast<size_t>(m_data.size()));
}

} // namespace CherryLink
