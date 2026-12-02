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

bool parseIntelHex(const QByteArray &raw, QByteArray &outBytes, uint32_t padToSize,
                   QString *errorOut)
{
    QVector<HexSegment> segments;
    uint32_t upperLinear = 0;
    uint32_t upperSeg = 0;
    uint64_t maxEnd = 0;
    bool eofSeen = false;

    const QList<QByteArray> lines = raw.split('\n');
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
            const uint64_t endAddr = static_cast<uint64_t>(absAddr) + payload.size();
            maxEnd = qMax(maxEnd, endAddr);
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

    const uint64_t finalSize = qMax<uint64_t>(maxEnd, padToSize);
    if (finalSize > 64ULL * 1024ULL * 1024ULL)
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("HEX address range exceeds 64 MB limit");
        }
        return false;
    }

    outBytes.fill(static_cast<char>(0xFF), static_cast<ByteIndex>(finalSize));
    for (const HexSegment &seg : segments)
    {
        if (static_cast<uint64_t>(seg.address) + seg.data.size() <= finalSize)
        {
            std::memcpy(outBytes.data() + seg.address, seg.data.constData(),
                        static_cast<size_t>(seg.data.size()));
        }
    }
    return true;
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

bool HexDocument::loadFromFile(const QString &filePath, uint32_t padToSize, QString *errorOut)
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
    const bool looksLikeHex =
        QFileInfo(filePath).suffix().compare(QStringLiteral("hex"), Qt::CaseInsensitive) == 0 ||
        raw.trimmed().startsWith(':');

    QByteArray loaded;
    if (looksLikeHex)
    {
        if (!parseIntelHex(raw, loaded, padToSize, errorOut))
        {
            return false;
        }
    }
    else
    {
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

    const bool writeHex =
        QFileInfo(filePath).suffix().compare(QStringLiteral("hex"), Qt::CaseInsensitive) == 0;

    if (!writeHex)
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
    else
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
