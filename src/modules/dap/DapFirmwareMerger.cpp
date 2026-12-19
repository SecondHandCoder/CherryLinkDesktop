#include "modules/dap/DapFirmwareMerger.h"

#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <algorithm>

namespace CherryLink
{
namespace
{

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

bool isElfSuffix(const QString &suffix)
{
    return suffix.compare(QStringLiteral("elf"), Qt::CaseInsensitive) == 0 ||
           suffix.compare(QStringLiteral("axf"), Qt::CaseInsensitive) == 0 ||
           suffix.compare(QStringLiteral("out"), Qt::CaseInsensitive) == 0;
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

bool looksLikeIntelHex(const QByteArray &raw)
{
    const QByteArray clean = stripUtf8Bom(raw);
    const QList<QByteArray> lines = clean.split('\n');
    for (const QByteArray &l : lines)
    {
        const QByteArray t = l.trimmed();
        if (!t.isEmpty())
        {
            return t.startsWith(':');
        }
    }
    return false;
}

bool looksLikeSrec(const QByteArray &raw)
{
    const QByteArray clean = stripUtf8Bom(raw);
    const QList<QByteArray> lines = clean.split('\n');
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

void appendCoalescedSegment(QVector<DapFirmwareMerger::FirmwareSegment> &segs,
                            uint64_t addr,
                            const QByteArray &data,
                            const QString &label)
{
    if (data.isEmpty())
    {
        return;
    }
    if (!segs.isEmpty())
    {
        auto &last = segs.last();
        if (last.sourceLabel == label &&
            last.address + static_cast<uint64_t>(last.data.size()) == addr)
        {
            last.data.append(data);
            return;
        }
    }
    segs.push_back({addr, data, label});
}

bool parseIntelHexSegments(const QByteArray &raw,
                           const QString &label,
                           QVector<DapFirmwareMerger::FirmwareSegment> &out,
                           QString *errorOut)
{
    out.clear();
    uint64_t upperLinear = 0;
    uint64_t upperSeg = 0;
    bool eofSeen = false;

    const QList<QByteArray> lines = stripUtf8Bom(raw).split('\n');
    for (int idx = 0; idx < lines.size(); ++idx)
    {
        const int lineNo = idx + 1;
        const QByteArray line = lines.at(idx).trimmed();
        if (line.isEmpty())
        {
            continue;
        }
        if (!line.startsWith(':'))
        {
            if (errorOut)
            {
                *errorOut = QStringLiteral("Invalid Intel HEX line %1 (missing ':')").arg(lineNo);
            }
            return false;
        }
        const QByteArray hexBody = line.mid(1);
        if ((hexBody.size() % 2) != 0)
        {
            if (errorOut)
            {
                *errorOut = QStringLiteral("Odd Intel HEX byte count at line %1").arg(lineNo);
            }
            return false;
        }
        for (char ch : hexBody)
        {
            const bool isHex =
                (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f') || (ch >= 'A' && ch <= 'F');
            if (!isHex)
            {
                if (errorOut)
                {
                    *errorOut = QStringLiteral("Invalid Intel HEX character at line %1").arg(lineNo);
                }
                return false;
            }
        }
        const QByteArray rec = QByteArray::fromHex(hexBody);
        if (rec.size() < 5)
        {
            if (errorOut)
            {
                *errorOut = QStringLiteral("Truncated Intel HEX record at line %1").arg(lineNo);
            }
            return false;
        }
        const uint8_t count = static_cast<uint8_t>(rec[0]);
        if (rec.size() != 5 + count)
        {
            if (errorOut)
            {
                *errorOut = QStringLiteral("Intel HEX length mismatch at line %1").arg(lineNo);
            }
            return false;
        }
        uint8_t sum = 0U;
        for (int i = 0; i < rec.size(); ++i)
        {
            sum = static_cast<uint8_t>(sum + static_cast<uint8_t>(rec[i]));
        }
        if (sum != 0U)
        {
            if (errorOut)
            {
                *errorOut = QStringLiteral("Intel HEX checksum mismatch at line %1").arg(lineNo);
            }
            return false;
        }

        const uint16_t offset = static_cast<uint16_t>((static_cast<uint8_t>(rec[1]) << 8) |
                                                      static_cast<uint8_t>(rec[2]));
        const uint8_t recType = static_cast<uint8_t>(rec[3]);
        const QByteArray payload = rec.mid(4, count);

        if (recType == 0x00U)
        {
            appendCoalescedSegment(out, upperLinear + upperSeg + offset, payload, label);
        }
        else if (recType == 0x01U)
        {
            eofSeen = true;
            break;
        }
        else if (recType == 0x02U && payload.size() == 2)
        {
            upperSeg = (static_cast<uint64_t>(static_cast<uint8_t>(payload[0])) << 8 |
                        static_cast<uint64_t>(static_cast<uint8_t>(payload[1])))
                       << 4;
            upperLinear = 0;
        }
        else if (recType == 0x04U && payload.size() == 2)
        {
            upperLinear = (static_cast<uint64_t>(static_cast<uint8_t>(payload[0])) << 8 |
                           static_cast<uint64_t>(static_cast<uint8_t>(payload[1])))
                          << 16;
            upperSeg = 0;
        }
    }

    if (!eofSeen && out.isEmpty())
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("No data records found in Intel HEX file");
        }
        return false;
    }
    if (out.isEmpty())
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("Intel HEX file contains no payload bytes");
        }
        return false;
    }
    return true;
}

bool parseSrecSegments(const QByteArray &raw,
                       const QString &label,
                       QVector<DapFirmwareMerger::FirmwareSegment> &out,
                       QString *errorOut)
{
    out.clear();
    const QList<QByteArray> lines = stripUtf8Bom(raw).split('\n');
    for (int idx = 0; idx < lines.size(); ++idx)
    {
        const int lineNo = idx + 1;
        const QByteArray line = lines.at(idx).trimmed();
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
            const bool isHex =
                (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f') || (ch >= 'A' && ch <= 'F');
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

        if (recType == '0' || recType == '5' || recType == '6')
        {
            continue;
        }
        if (recType == '1' || recType == '2' || recType == '3')
        {
            const int addrBytes = (recType == '1') ? 2 : (recType == '2' ? 3 : 4);
            if (static_cast<int>(count) < addrBytes + 1)
            {
                if (errorOut)
                {
                    *errorOut = QStringLiteral("Truncated S%1 address at line %2")
                                    .arg(recType)
                                    .arg(lineNo);
                }
                return false;
            }
            uint64_t addr = 0U;
            for (int i = 0; i < addrBytes; ++i)
            {
                addr = (addr << 8) | static_cast<uint8_t>(rec[1 + i]);
            }
            const int dataLen = rec.size() - 1 - (1 + addrBytes);
            if (dataLen > 0)
            {
                appendCoalescedSegment(out, addr, rec.mid(1 + addrBytes, dataLen), label);
            }
        }
        else if (recType == '7' || recType == '8' || recType == '9')
        {
            break;
        }
        else
        {
            if (errorOut)
            {
                *errorOut = QStringLiteral("Unsupported SREC type 'S%1' at line %2")
                                .arg(recType)
                                .arg(lineNo);
            }
            return false;
        }
    }

    if (out.isEmpty())
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("No data records found in SREC file");
        }
        return false;
    }
    return true;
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

QByteArray formatIntelHexRecord(uint8_t count,
                                uint16_t addr,
                                uint8_t recType,
                                const uint8_t *data)
{
    QByteArray raw;
    raw.reserve(5 + count);
    raw.append(static_cast<char>(count));
    raw.append(static_cast<char>((addr >> 8) & 0xFFU));
    raw.append(static_cast<char>(addr & 0xFFU));
    raw.append(static_cast<char>(recType));
    for (uint8_t i = 0; i < count; ++i)
    {
        raw.append(static_cast<char>(data[i]));
    }
    uint8_t sum = 0U;
    for (char c : raw)
    {
        sum = static_cast<uint8_t>(sum + static_cast<uint8_t>(c));
    }
    const uint8_t checksum = static_cast<uint8_t>((0x100U - sum) & 0xFFU);
    raw.append(static_cast<char>(checksum));

    QByteArray line;
    line.reserve(1 + raw.size() * 2 + 2);
    line.append(':');
    line.append(raw.toHex().toUpper());
    line.append("\r\n");
    return line;
}

} // namespace

bool DapFirmwareMerger::isElfPath(const QString &filePath)
{
    const QString suffix = QFileInfo(filePath).suffix();
    if (isElfSuffix(suffix))
    {
        return true;
    }
    QFile f(filePath);
    if (f.open(QIODevice::ReadOnly))
    {
        const QByteArray hdr = f.read(4);
        if (hdr.size() == 4 && hdr == QByteArray("\x7F" "ELF", 4))
        {
            return true;
        }
    }
    return false;
}

bool DapFirmwareMerger::parseAddressOrLength(const QString &text, uint64_t &valueOut)
{
    const QString t = text.trimmed();
    if (t.isEmpty() || t.startsWith(QLatin1Char('-')) || t.startsWith(QLatin1Char('+')))
    {
        return false;
    }
    bool ok = false;
    if (t.startsWith(QStringLiteral("0x"), Qt::CaseInsensitive))
    {
        const QString hex = t.mid(2).trimmed();
        if (hex.isEmpty())
        {
            return false;
        }
        valueOut = hex.toULongLong(&ok, 16);
        return ok;
    }
    valueOut = t.toULongLong(&ok, 10);
    return ok;
}

bool DapFirmwareMerger::parseFirmwareFileSegments(const QString &filePath,
                                                  uint64_t binBaseAddress,
                                                  QString &formatOut,
                                                  QVector<FirmwareSegment> &segmentsOut,
                                                  QString *errorOut)
{
    segmentsOut.clear();
    formatOut.clear();

    QFile f(filePath);
    if (!f.open(QIODevice::ReadOnly))
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("Cannot open file: %1").arg(filePath);
        }
        return false;
    }
    const QByteArray raw = f.readAll();
    const QString suffix = QFileInfo(filePath).suffix();
    const QString label = QFileInfo(filePath).fileName();

    if (isElfSuffix(suffix) || (raw.size() >= 4 && raw.left(4) == QByteArray("\x7F" "ELF", 4)))
    {
        formatOut = QStringLiteral("ELF");
        if (errorOut)
        {
            *errorOut = QStringLiteral("ELF files require sidecar inspect_firmware");
        }
        return false;
    }

    if (isIntelHexSuffix(suffix) || (!isSrecSuffix(suffix) && looksLikeIntelHex(raw)))
    {
        formatOut = QStringLiteral("HEX");
        return parseIntelHexSegments(raw, label, segmentsOut, errorOut);
    }

    if (isSrecSuffix(suffix) || looksLikeSrec(raw))
    {
        formatOut = QStringLiteral("SREC");
        return parseSrecSegments(raw, label, segmentsOut, errorOut);
    }

    if (raw.isEmpty())
    {
        formatOut = QStringLiteral("BIN");
        if (errorOut)
        {
            *errorOut = QStringLiteral("Firmware file is empty");
        }
        return false;
    }

    formatOut = QStringLiteral("BIN");
    segmentsOut.push_back({binBaseAddress, raw, label});
    return true;
}

QVector<DapFirmwareMerger::OverlapConflict> DapFirmwareMerger::detectOverlaps(
    const QVector<FirmwareSegment> &segments)
{
    QVector<FirmwareSegment> sorted;
    sorted.reserve(segments.size());
    for (const auto &s : segments)
    {
        if (!s.data.isEmpty())
        {
            sorted.push_back(s);
        }
    }
    std::sort(sorted.begin(), sorted.end(), [](const FirmwareSegment &a, const FirmwareSegment &b) {
        if (a.address != b.address)
        {
            return a.address < b.address;
        }
        return a.data.size() > b.data.size();
    });

    QVector<OverlapConflict> conflicts;
    if (sorted.size() < 2)
    {
        return conflicts;
    }

    const FirmwareSegment *active = &sorted.first();
    uint64_t activeEnd = active->address + static_cast<uint64_t>(active->data.size());

    for (int i = 1; i < sorted.size(); ++i)
    {
        const FirmwareSegment &cur = sorted.at(i);
        const uint64_t curEnd = cur.address + static_cast<uint64_t>(cur.data.size());
        if (cur.address < activeEnd)
        {
            OverlapConflict c;
            c.fileA = active->sourceLabel;
            c.fileB = cur.sourceLabel;
            c.overlapStart = cur.address;
            c.overlapEnd = qMin(activeEnd, curEnd);
            conflicts.push_back(c);
        }
        if (curEnd > activeEnd)
        {
            active = &cur;
            activeEnd = curEnd;
        }
    }
    return conflicts;
}

bool DapFirmwareMerger::writeMergedSrec(const QVector<FirmwareSegment> &segments,
                                        const QString &outputPath,
                                        QString *errorOut)
{
    QVector<FirmwareSegment> valid;
    for (const auto &s : segments)
    {
        if (!s.data.isEmpty())
        {
            const uint64_t endInclusive = s.address + static_cast<uint64_t>(s.data.size()) - 1ULL;
            if (endInclusive > 0xFFFFFFFFULL)
            {
                if (errorOut)
                {
                    *errorOut = QStringLiteral("Segment address exceeds 32-bit range");
                }
                return false;
            }
            valid.push_back(s);
        }
    }
    if (valid.isEmpty())
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("No valid firmware segments to write");
        }
        return false;
    }
    if (!detectOverlaps(valid).isEmpty())
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("Cannot merge overlapping firmware segments");
        }
        return false;
    }

    std::sort(valid.begin(), valid.end(), [](const FirmwareSegment &a, const FirmwareSegment &b) {
        return a.address < b.address;
    });

    QSaveFile file(outputPath);
    if (!file.open(QIODevice::WriteOnly))
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("Failed to create output file: %1").arg(file.errorString());
        }
        return false;
    }

    const QByteArray hdr("CherryLink");
    file.write(formatSrecRecord('0', 0U, 2,
                                reinterpret_cast<const uint8_t *>(hdr.constData()), hdr.size()));

    for (const FirmwareSegment &seg : valid)
    {
        const uint8_t *ptr = reinterpret_cast<const uint8_t *>(seg.data.constData());
        int remaining = seg.data.size();
        uint32_t addr = static_cast<uint32_t>(seg.address);
        while (remaining > 0)
        {
            const int chunk = qMin(16, remaining);
            file.write(formatSrecRecord('3', addr, 4, ptr, chunk));
            ptr += chunk;
            addr += static_cast<uint32_t>(chunk);
            remaining -= chunk;
        }
    }

    const uint32_t entryAddr = static_cast<uint32_t>(valid.first().address);
    file.write(formatSrecRecord('7', entryAddr, 4, nullptr, 0));

    if (!file.commit())
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("Failed to save merged SREC: %1").arg(file.errorString());
        }
        return false;
    }
    return true;
}

bool DapFirmwareMerger::writeMergedIntelHex(const QVector<FirmwareSegment> &segments,
                                            const QString &outputPath,
                                            QString *errorOut)
{
    QVector<FirmwareSegment> valid;
    for (const auto &s : segments)
    {
        if (!s.data.isEmpty())
        {
            const uint64_t endInclusive = s.address + static_cast<uint64_t>(s.data.size()) - 1ULL;
            if (endInclusive > 0xFFFFFFFFULL)
            {
                if (errorOut)
                {
                    *errorOut = QStringLiteral("Segment address exceeds 32-bit range");
                }
                return false;
            }
            valid.push_back(s);
        }
    }
    if (valid.isEmpty())
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("No valid firmware segments to write");
        }
        return false;
    }
    if (!detectOverlaps(valid).isEmpty())
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("Cannot merge overlapping firmware segments");
        }
        return false;
    }

    std::sort(valid.begin(), valid.end(), [](const FirmwareSegment &a, const FirmwareSegment &b) {
        return a.address < b.address;
    });

    QSaveFile file(outputPath);
    if (!file.open(QIODevice::WriteOnly))
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("Failed to create output file: %1").arg(file.errorString());
        }
        return false;
    }

    bool hasExtAddr = false;
    uint16_t curExtAddr = 0;

    for (const FirmwareSegment &seg : valid)
    {
        const uint8_t *ptr = reinterpret_cast<const uint8_t *>(seg.data.constData());
        int remaining = seg.data.size();
        uint32_t addr = static_cast<uint32_t>(seg.address);

        while (remaining > 0)
        {
            const uint16_t extAddr = static_cast<uint16_t>((addr >> 16) & 0xFFFFU);
            if (!hasExtAddr || extAddr != curExtAddr)
            {
                const uint8_t extBytes[2] = {static_cast<uint8_t>((extAddr >> 8) & 0xFFU),
                                             static_cast<uint8_t>(extAddr & 0xFFU)};
                file.write(formatIntelHexRecord(2, 0, 0x04U, extBytes));
                curExtAddr = extAddr;
                hasExtAddr = true;
            }
            const uint16_t lowAddr = static_cast<uint16_t>(addr & 0xFFFFU);
            const int untilBoundary = 0x10000 - static_cast<int>(lowAddr);
            const int chunk = qMin(16, qMin(remaining, untilBoundary));
            file.write(formatIntelHexRecord(static_cast<uint8_t>(chunk), lowAddr, 0x00U, ptr));
            ptr += chunk;
            addr += static_cast<uint32_t>(chunk);
            remaining -= chunk;
        }
    }

    file.write(QByteArray(":00000001FF\r\n"));
    if (!file.commit())
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("Failed to save merged Intel HEX: %1").arg(file.errorString());
        }
        return false;
    }
    return true;
}

} // namespace CherryLink
