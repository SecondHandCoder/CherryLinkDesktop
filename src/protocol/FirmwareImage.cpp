#include "protocol/FirmwareImage.h"

#include "core/HardwareTypes.h"

#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <algorithm>
#include <cstring>

namespace CherryLink
{
namespace
{
inline uint32_t readLe32(const uint8_t *p)
{
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

bool isValidAppVectorTable(const uint8_t *data, int len)
{
    if (len <= 8)
    {
        return false;
    }
    const uint32_t msp = readLe32(data);
    const uint32_t resetVec = readLe32(data + 4);
    if (msp != ProtocolConstants::kChipSramEnd)
    {
        return false;
    }
    if (resetVec < (ProtocolConstants::kAppStartAddress + 1U) ||
        resetVec >= (ProtocolConstants::kAppStartAddress + ProtocolConstants::kAppMaxSize) ||
        (resetVec & 1U) == 0U)
    {
        return false;
    }
    return true;
}

bool isValidBootVectorTable(const uint8_t *data, int len)
{
    if (len < 8)
    {
        return false;
    }
    const uint32_t msp = readLe32(data);
    const uint32_t resetVec = readLe32(data + 4);
    if (msp != ProtocolConstants::kChipSramEnd)
    {
        return false;
    }
    if (resetVec < 0x08000001U || resetVec >= ProtocolConstants::kAppStartAddress ||
        (resetVec & 1U) == 0U)
    {
        return false;
    }
    return true;
}

bool parseIntelHex(const QByteArray &raw,
                   QByteArray &outAppBytes,
                   bool &outContainsBootRegion,
                   QString *errorOut)
{
    outAppBytes.clear();
    outContainsBootRegion = false;

    const QString text = QString::fromUtf8(raw);
    const QStringList lines = text.split(QRegularExpression(QStringLiteral("[\r\n]+")), Qt::SkipEmptyParts);

    constexpr uint32_t kAppStart = ProtocolConstants::kAppStartAddress;
    constexpr uint32_t kAppEnd = kAppStart + ProtocolConstants::kAppMaxSize;

    QByteArray imageBuf(static_cast<int>(ProtocolConstants::kAppMaxSize), static_cast<char>(0xFF));
    uint32_t maxAppOffset = 0;
    bool hasAppData = false;
    bool sawEof = false;

    uint32_t upperBase = 0; // from record type 02 / 04

    for (int lineIdx = 0; lineIdx < lines.size(); ++lineIdx)
    {
        const QString line = lines.at(lineIdx).trimmed();
        if (line.isEmpty())
        {
            continue;
        }
        if (!line.startsWith(QLatin1Char(':')))
        {
            if (errorOut)
            {
                *errorOut = QStringLiteral("Invalid Intel HEX line %1 (missing ':')").arg(lineIdx + 1);
            }
            return false;
        }

        const QByteArray hexBytes = QByteArray::fromHex(line.mid(1).toLatin1());
        if (hexBytes.size() < 5)
        {
            if (errorOut)
            {
                *errorOut = QStringLiteral("Truncated Intel HEX record at line %1").arg(lineIdx + 1);
            }
            return false;
        }

        const uint8_t recLen = static_cast<uint8_t>(hexBytes[0]);
        if (hexBytes.size() != 5 + recLen)
        {
            if (errorOut)
            {
                *errorOut = QStringLiteral("Length mismatch in Intel HEX line %1").arg(lineIdx + 1);
            }
            return false;
        }

        uint8_t sum = 0;
        for (int i = 0; i < hexBytes.size(); ++i)
        {
            sum = static_cast<uint8_t>(sum + static_cast<uint8_t>(hexBytes[i]));
        }
        if (sum != 0)
        {
            if (errorOut)
            {
                *errorOut = QStringLiteral("Checksum error in Intel HEX line %1").arg(lineIdx + 1);
            }
            return false;
        }

        const uint16_t addr16 =
            (static_cast<uint16_t>(static_cast<uint8_t>(hexBytes[1])) << 8) |
            static_cast<uint8_t>(hexBytes[2]);
        const uint8_t recType = static_cast<uint8_t>(hexBytes[3]);
        const auto *payload = reinterpret_cast<const uint8_t *>(hexBytes.constData() + 4);

        if (recType == 0x00U)
        {
            const uint32_t baseAddr = upperBase + addr16;
            for (uint8_t i = 0; i < recLen; ++i)
            {
                const uint32_t addr = baseAddr + i;
                if (addr >= 0x08000000U && addr < kAppStart)
                {
                    outContainsBootRegion = true;
                }
                else if (addr >= kAppStart && addr < kAppEnd)
                {
                    const uint32_t off = addr - kAppStart;
                    imageBuf[static_cast<int>(off)] = static_cast<char>(payload[i]);
                    maxAppOffset = qMax(maxAppOffset, off + 1U);
                    hasAppData = true;
                }
            }
        }
        else if (recType == 0x01U)
        {
            sawEof = true;
            break;
        }
        else if (recType == 0x02U && recLen == 2U)
        {
            const uint32_t seg = (static_cast<uint32_t>(payload[0]) << 8) | payload[1];
            upperBase = seg << 4;
        }
        else if (recType == 0x04U && recLen == 2U)
        {
            const uint32_t lin = (static_cast<uint32_t>(payload[0]) << 8) | payload[1];
            upperBase = lin << 16;
        }
    }

    if (!sawEof && !hasAppData)
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("Intel HEX file has no EOF or valid application records");
        }
        return false;
    }
    if (!hasAppData || maxAppOffset <= 8U)
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("Intel HEX contains no firmware in 0x08002000..0x0801FFFF");
        }
        return false;
    }

    outAppBytes = imageBuf.left(static_cast<int>(maxAppOffset));
    return true;
}

bool finalizeAppImage(const QByteArray &appBytes,
                      bool extractedFromMerged,
                      const QString &format,
                      FirmwareImage &out,
                      QString *errorOut)
{
    if (appBytes.size() <= 8 ||
        static_cast<uint32_t>(appBytes.size()) > ProtocolConstants::kAppMaxSize)
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("Application firmware size (%1 B) out of valid range (9..%2 B)")
                            .arg(appBytes.size())
                            .arg(ProtocolConstants::kAppMaxSize);
        }
        return false;
    }

    if (!isValidAppVectorTable(reinterpret_cast<const uint8_t *>(appBytes.constData()),
                               appBytes.size()))
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral(
                "Invalid CH32F205 Application vector table (expected MSP=0x20008000 and Reset in 0x08002001..0x0801FFFF)");
        }
        return false;
    }

    out.rawAppBytes = appBytes;
    out.extractedFromMergedBootApp = extractedFromMerged;
    out.sourceFormat = format;

    const uint32_t pageSz = ProtocolConstants::kFlashPageSize;
    const uint32_t rawSz = static_cast<uint32_t>(appBytes.size());
    out.totalPages = (rawSz + pageSz - 1U) / pageSz;
    const uint32_t paddedSz = out.totalPages * pageSz;

    out.paddedAppBytes = appBytes;
    if (paddedSz > rawSz)
    {
        out.paddedAppBytes.append(static_cast<int>(paddedSz - rawSz), static_cast<char>(0xFF));
    }

    out.hardwareCrc32 = FirmwareImage::calcCh32HardwareCrc32(
        reinterpret_cast<const uint8_t *>(out.paddedAppBytes.constData()),
        static_cast<size_t>(out.paddedAppBytes.size()));
    return true;
}
} // namespace

uint32_t FirmwareImage::calcCh32HardwareCrc32(const uint8_t *data, size_t byteLen)
{
    uint32_t crc = 0xFFFFFFFFU;
    for (size_t offset = 0; offset + 4U <= byteLen; offset += 4U)
    {
        const uint32_t word = readLe32(data + offset);
        crc ^= word;
        for (int bit = 0; bit < 32; ++bit)
        {
            if (crc & 0x80000000U)
            {
                crc = (crc << 1U) ^ 0x04C11DB7U;
            }
            else
            {
                crc <<= 1U;
            }
        }
    }
    return crc;
}

int FirmwareImage::parseVersionDate(const QString &tagOrVersion)
{
    static const QRegularExpression re(QStringLiteral("^[vV]?(\\d{8})$"));
    const QRegularExpressionMatch m = re.match(tagOrVersion.trimmed());
    if (!m.hasMatch())
    {
        return 0;
    }
    bool ok = false;
    const int val = m.captured(1).toInt(&ok);
    return ok ? val : 0;
}

bool FirmwareImage::loadFromFile(const QString &filePath, FirmwareImage &out, QString *errorOut)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly))
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("Failed to open firmware file: %1").arg(file.errorString());
        }
        return false;
    }
    const QByteArray raw = file.readAll();
    return loadFromBytes(raw, QFileInfo(filePath).fileName(), out, errorOut);
}

bool FirmwareImage::loadFromBytes(const QByteArray &raw,
                                  const QString &fileNameHint,
                                  FirmwareImage &out,
                                  QString *errorOut)
{
    out = FirmwareImage {};
    if (raw.isEmpty())
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("Firmware file is empty");
        }
        return false;
    }

    const bool looksLikeHex =
        fileNameHint.endsWith(QStringLiteral(".hex"), Qt::CaseInsensitive) ||
        raw.trimmed().startsWith(':');

    if (looksLikeHex)
    {
        QByteArray appBytes;
        bool hasBootRegion = false;
        if (!parseIntelHex(raw, appBytes, hasBootRegion, errorOut))
        {
            return false;
        }
        return finalizeAppImage(appBytes, hasBootRegion, QStringLiteral("HEX"), out, errorOut);
    }

    // Raw .bin handling: auto-detect merged CherryLinkBootApp*.bin vs standalone App .bin
    const auto *bytes = reinterpret_cast<const uint8_t *>(raw.constData());
    const int len = raw.size();
    const int bootSz = static_cast<int>(ProtocolConstants::kBootPartitionSize);

    if (len > bootSz && len <= 0x20000 && isValidBootVectorTable(bytes, len) &&
        isValidAppVectorTable(bytes + bootSz, len - bootSz))
    {
        return finalizeAppImage(
            raw.mid(bootSz), true, QStringLiteral("BIN"), out, errorOut);
    }

    return finalizeAppImage(raw, false, QStringLiteral("BIN"), out, errorOut);
}

} // namespace CherryLink
