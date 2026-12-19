#include "modules/flash/ChipDatabase.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <algorithm>

namespace CherryLink
{
namespace
{

uint8_t parseHexU8(const QJsonValue &val, uint8_t defVal)
{
    if (val.isDouble())
    {
        return static_cast<uint8_t>(val.toInt());
    }
    const QString s = val.toString().trimmed();
    if (s.isEmpty())
    {
        return defVal;
    }
    bool ok = false;
    const uint v = s.toUInt(&ok, 0);
    return ok ? static_cast<uint8_t>(v & 0xFFU) : defVal;
}

uint32_t parseHexU24(const QString &hex)
{
    bool ok = false;
    const uint32_t v = hex.trimmed().toUInt(&ok, 16);
    return ok ? (v & 0xFFFFFFU) : 0U;
}

bool isSpansionLegacyFlSeries(uint32_t jedecId)
{
    const uint8_t mfg = static_cast<uint8_t>((jedecId >> 16) & 0xFFU);
    const uint8_t memType = static_cast<uint8_t>((jedecId >> 8) & 0xFFU);
    const uint8_t capCode = static_cast<uint8_t>(jedecId & 0xFFU);
    return (mfg == 0x01U && memType == 0x02U && capCode >= 0x12U && capCode <= 0x16U);
}

uint32_t decodeJedecCapacityBytes(uint32_t jedecId)
{
    const uint8_t capCode = static_cast<uint8_t>(jedecId & 0xFFU);
    if (isSpansionLegacyFlSeries(jedecId))
    {
        return (1U << (capCode + 1U));
    }
    if (capCode >= 0x10U && capCode <= 0x19U)
    {
        return (1U << capCode);
    }
    switch (capCode)
    {
    case 0x1AU:
        return 64U * 1024U * 1024U; // Macronix 512 Mbit
    case 0x1BU:
        return 128U * 1024U * 1024U; // Macronix 1 Gbit
    case 0x20U:
        return 64U * 1024U * 1024U; // GigaDevice / Winbond / Micron 512 Mbit
    case 0x21U:
        return 128U * 1024U * 1024U; // 1 Gbit
    case 0x22U:
        return 256U * 1024U * 1024U; // 2 Gbit
    default:
        return 0U;
    }
}

} // namespace

PinoutMode ChipEntry::busPinoutMode() const
{
    switch (category)
    {
    case ChipCategory::SpiFlash:
    case ChipCategory::SpiEeprom:
        return PinoutMode::Spi;
    case ChipCategory::I2cEeprom:
        return PinoutMode::I2c;
    case ChipCategory::MicrowireEeprom:
    default:
        return PinoutMode::Microwire;
    }
}

QString ChipEntry::formatCapacity(uint32_t bytes)
{
    if (bytes >= 1024U * 1024U && (bytes % (1024U * 1024U)) == 0U)
    {
        return QStringLiteral("%1 MB").arg(bytes / (1024U * 1024U));
    }
    if (bytes >= 1024U && (bytes % 1024U) == 0U)
    {
        return QStringLiteral("%1 KB").arg(bytes / 1024U);
    }
    return QStringLiteral("%1 B").arg(bytes);
}

QString ChipEntry::displayName() const
{
    return QStringLiteral("%1 (%2)").arg(name, formatCapacity(capacityBytes));
}

bool ChipDatabase::loadDefault(QString *errorOut)
{
    QStringList candidates;
    if (QCoreApplication::instance())
    {
        const QDir appDir(QCoreApplication::applicationDirPath());
        candidates << appDir.filePath(QStringLiteral("db/chips_db.json"))
                   << appDir.filePath(QStringLiteral("../resources/db/chips_db.json"));
    }
    candidates << QStringLiteral("resources/db/chips_db.json")
               << QStringLiteral("db/chips_db.json");

    QString lastErr;
    for (const QString &path : candidates)
    {
        if (QFile::exists(path))
        {
            if (loadFromFile(path, &lastErr))
            {
                return true;
            }
        }
    }

    if (errorOut)
    {
        *errorOut = lastErr.isEmpty() ? QStringLiteral("chips_db.json not found") : lastErr;
    }
    return false;
}

bool ChipDatabase::loadFromFile(const QString &filePath, QString *errorOut)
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

    QJsonParseError jerr;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &jerr);
    if (jerr.error != QJsonParseError::NoError || !doc.isObject())
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("Invalid JSON in %1: %2").arg(filePath, jerr.errorString());
        }
        return false;
    }

    const QJsonObject root = doc.object();
    QVector<ChipEntry> loaded;

    // 1. spi_flash
    for (const QJsonValue &v : root.value(QStringLiteral("spi_flash")).toArray())
    {
        const QJsonObject o = v.toObject();
        ChipEntry c;
        c.category = ChipCategory::SpiFlash;
        c.vendor = o.value(QStringLiteral("vendor")).toString();
        c.name = o.value(QStringLiteral("name")).toString();
        c.jedecIdHex = o.value(QStringLiteral("jedec_id")).toString().toUpper();
        c.jedecId = parseHexU24(c.jedecIdHex);
        c.capacityBytes = static_cast<uint32_t>(o.value(QStringLiteral("capacity_bytes")).toDouble());
        c.pageSize = static_cast<uint16_t>(o.value(QStringLiteral("page_size")).toInt(256));
        c.sectorSize = static_cast<uint32_t>(o.value(QStringLiteral("sector_size")).toDouble(4096));
        c.blockSize = static_cast<uint32_t>(o.value(QStringLiteral("block_size")).toDouble(65536));
        c.readOp = parseHexU8(o.value(QStringLiteral("read_op")), 0x03U);
        c.progOp = parseHexU8(o.value(QStringLiteral("prog_op")), 0x02U);
        c.sectorEraseOp = parseHexU8(o.value(QStringLiteral("sector_erase_op")), 0x20U);
        c.blockEraseOp = parseHexU8(o.value(QStringLiteral("block_erase_op")), 0xD8U);
        c.chipEraseOp = parseHexU8(o.value(QStringLiteral("chip_erase_op")), 0xC7U);
        c.addrBytes = static_cast<uint8_t>(o.value(QStringLiteral("addr_bytes")).toInt(3));
        c.fourByteMode = o.value(QStringLiteral("four_byte_mode")).toBool(false);
        c.wipTimeoutMs = static_cast<uint16_t>(o.value(QStringLiteral("wip_timeout_ms")).toInt(100));
        if (c.isValid())
        {
            loaded.push_back(std::move(c));
        }
    }

    // 2. eeprom_spi
    for (const QJsonValue &v : root.value(QStringLiteral("eeprom_spi")).toArray())
    {
        const QJsonObject o = v.toObject();
        ChipEntry c;
        c.category = ChipCategory::SpiEeprom;
        c.vendor = o.value(QStringLiteral("vendor")).toString();
        c.name = o.value(QStringLiteral("name")).toString();
        c.capacityBytes = static_cast<uint32_t>(o.value(QStringLiteral("capacity_bytes")).toDouble());
        c.addrBytes = static_cast<uint8_t>(o.value(QStringLiteral("addr_bytes")).toInt(2));
        c.pageSize = static_cast<uint16_t>(o.value(QStringLiteral("page_size")).toInt(32));
        c.writeDelayMs = static_cast<uint16_t>(o.value(QStringLiteral("write_delay_ms")).toInt(10));
        c.readOp = 0x03U;
        c.progOp = 0x02U;
        c.wipTimeoutMs = qMax<uint16_t>(50U, c.writeDelayMs * 4U);
        if (c.isValid())
        {
            loaded.push_back(std::move(c));
        }
    }

    // 3. eeprom_i2c
    for (const QJsonValue &v : root.value(QStringLiteral("eeprom_i2c")).toArray())
    {
        const QJsonObject o = v.toObject();
        ChipEntry c;
        c.category = ChipCategory::I2cEeprom;
        c.vendor = o.value(QStringLiteral("vendor")).toString();
        c.name = o.value(QStringLiteral("name")).toString();
        c.capacityBytes = static_cast<uint32_t>(o.value(QStringLiteral("capacity_bytes")).toDouble());
        c.devAddr7b = parseHexU8(o.value(QStringLiteral("dev_addr_7b")), 0x50U);
        c.addrBytes = static_cast<uint8_t>(o.value(QStringLiteral("addr_bytes")).toInt(1));
        c.blkBits = static_cast<uint8_t>(o.value(QStringLiteral("blk_bits")).toInt(0));
        c.pageSize = static_cast<uint16_t>(o.value(QStringLiteral("page_size")).toInt(16));
        c.writeDelayMs = static_cast<uint16_t>(o.value(QStringLiteral("write_delay_ms")).toInt(10));
        if (c.isValid())
        {
            loaded.push_back(std::move(c));
        }
    }

    m_chips = std::move(loaded);
    return !m_chips.isEmpty();
}

QVector<ChipEntry> ChipDatabase::chipsForBus(PinoutMode busMode) const
{
    QVector<ChipEntry> out;
    for (const ChipEntry &c : m_chips)
    {
        if (c.busPinoutMode() == busMode)
        {
            out.push_back(c);
        }
    }
    return out;
}

QStringList ChipDatabase::vendorsForBus(PinoutMode busMode) const
{
    QStringList out;
    QSet<QString> seen;
    for (const ChipEntry &c : m_chips)
    {
        if (c.busPinoutMode() != busMode)
        {
            continue;
        }
        const QString v = c.vendor.trimmed();
        const QString key = v.toLower();
        if (!v.isEmpty() && !seen.contains(key))
        {
            seen.insert(key);
            out.push_back(v);
        }
    }
    std::sort(out.begin(), out.end(), [](const QString &a, const QString &b) {
        return QString::compare(a, b, Qt::CaseInsensitive) < 0;
    });
    return out;
}

QVector<ChipEntry> ChipDatabase::filterChips(PinoutMode busMode,
                                             const QString &vendor,
                                             const QString &keyword) const
{
    const QString trimmedVendor = vendor.trimmed();
    const QString trimmedKey = keyword.trimmed();

    QVector<ChipEntry> out;
    for (const ChipEntry &c : m_chips)
    {
        if (c.busPinoutMode() != busMode)
        {
            continue;
        }
        if (!trimmedVendor.isEmpty() &&
            c.vendor.compare(trimmedVendor, Qt::CaseInsensitive) != 0)
        {
            continue;
        }
        if (!trimmedKey.isEmpty())
        {
            const bool matchName = c.name.contains(trimmedKey, Qt::CaseInsensitive);
            const bool matchVendor = c.vendor.contains(trimmedKey, Qt::CaseInsensitive);
            const bool matchJedec =
                !c.jedecIdHex.isEmpty() && c.jedecIdHex.contains(trimmedKey, Qt::CaseInsensitive);
            if (!matchName && !matchVendor && !matchJedec)
            {
                continue;
            }
        }
        out.push_back(c);
    }
    return out;
}

const ChipEntry *ChipDatabase::findByJedecId(uint32_t jedecId) const
{
    const uint32_t masked = jedecId & 0xFFFFFFU;
    if (masked == 0U || masked == 0xFFFFFFU)
    {
        return nullptr;
    }
    for (const ChipEntry &c : m_chips)
    {
        if (c.category == ChipCategory::SpiFlash && c.jedecId == masked)
        {
            return &c;
        }
    }
    return nullptr;
}

const ChipEntry *ChipDatabase::findByName(const QString &name) const
{
    for (const ChipEntry &c : m_chips)
    {
        if (c.name.compare(name, Qt::CaseInsensitive) == 0)
        {
            return &c;
        }
    }
    return nullptr;
}

int ChipDatabase::countByCategory(ChipCategory cat) const
{
    int cnt = 0;
    for (const ChipEntry &c : m_chips)
    {
        if (c.category == cat)
        {
            ++cnt;
        }
    }
    return cnt;
}

QString ChipDatabase::vendorNameFromJedecId(uint32_t jedecId)
{
    const uint8_t mfg = static_cast<uint8_t>((jedecId >> 16) & 0xFFU);
    switch (mfg)
    {
    case 0xEFU:
        return QStringLiteral("Winbond");
    case 0xC8U:
        return QStringLiteral("GigaDevice");
    case 0xC2U:
        return QStringLiteral("Macronix");
    case 0x85U:
        return QStringLiteral("Puya");
    case 0x68U:
        return QStringLiteral("Boya");
    case 0x20U:
        return QStringLiteral("XMC/Micron");
    case 0x5EU:
        return QStringLiteral("Zbit");
    case 0x0BU:
        return QStringLiteral("XTX");
    case 0x1CU:
        return QStringLiteral("EON");
    case 0x9DU:
        return QStringLiteral("ISSI");
    case 0x01U:
        return QStringLiteral("Spansion/Infineon");
    case 0xBFU:
        return QStringLiteral("Microchip/SST");
    case 0xA1U:
        return QStringLiteral("FudanMicro");
    case 0x1FU:
        return QStringLiteral("Adesto");
    default:
        return QStringLiteral("Generic");
    }
}

std::optional<ChipEntry> ChipDatabase::synthesizeSpiChip(uint32_t jedecId,
                                                         const ProgrammerProtocol::SfdpInfo &sfdp,
                                                         const ChipEntry *dbMatch)
{
    const uint32_t maskedId = jedecId & 0xFFFFFFU;
    const bool jedecValid = (maskedId != 0x000000U && maskedId != 0xFFFFFFU);
    if (!sfdp.valid && !jedecValid)
    {
        return std::nullopt;
    }

    const QString jedecHex = QStringLiteral("%1").arg(maskedId, 6, 16, QLatin1Char('0')).toUpper();

    if (sfdp.valid)
    {
        ChipEntry c;
        c.category = ChipCategory::SpiFlash;
        c.jedecId = maskedId;
        c.jedecIdHex = jedecValid ? jedecHex : QStringLiteral("SFDP");
        c.capacityBytes = sfdp.capacityBytes;
        c.pageSize = sfdp.pageSize;
        c.sectorSize = sfdp.sectorSize;
        c.blockSize = sfdp.blockSize;
        c.sectorEraseOp = sfdp.sectorEraseOp;
        c.blockEraseOp = sfdp.blockEraseOp;
        c.addrBytes = sfdp.addrBytes;
        c.fourByteMode = sfdp.fourByteMode;
        if (c.fourByteMode)
        {
            c.readOp = (sfdp.has4Bait && sfdp.supportsNative4BRead) ? sfdp.read4BOp : 0x13U;
            c.progOp = (sfdp.has4Bait && sfdp.supportsNative4BProg) ? sfdp.prog4BOp : 0x12U;
            if (sfdp.has4Bait && sfdp.supportsNative4BSectorErase)
            {
                c.sectorEraseOp = sfdp.sectorErase4BOp;
            }
            if (sfdp.has4Bait && sfdp.supportsNative4BBlockErase)
            {
                c.blockEraseOp = sfdp.blockErase4BOp;
            }
        }
        else
        {
            c.readOp = 0x03U;
            c.progOp = 0x02U;
        }
        c.chipEraseOp = 0xC7U;
        c.wipTimeoutMs =
            (c.capacityBytes >= 64U * 1024U * 1024U) ? 200U : (c.fourByteMode ? 150U : 100U);

        if (dbMatch != nullptr && dbMatch->capacityBytes == sfdp.capacityBytes)
        {
            c.vendor = dbMatch->vendor;
            c.name = dbMatch->name;
            if (dbMatch->fourByteMode == c.fourByteMode)
            {
                c.readOp = dbMatch->readOp;
                c.progOp = dbMatch->progOp;
                c.sectorEraseOp = dbMatch->sectorEraseOp;
                c.blockEraseOp = dbMatch->blockEraseOp;
                c.chipEraseOp = dbMatch->chipEraseOp;
            }
        }
        else if (jedecValid)
        {
            c.vendor = vendorNameFromJedecId(maskedId);
            c.name = QStringLiteral("%1 SFDP [%2]").arg(c.vendor, jedecHex);
        }
        else
        {
            c.vendor = QStringLiteral("SFDP");
            c.name = QStringLiteral("SFDP SPI Flash");
        }
        return c;
    }

    if (dbMatch != nullptr)
    {
        return *dbMatch;
    }

    const uint32_t decodedCap = decodeJedecCapacityBytes(maskedId);
    if (decodedCap > 0U)
    {
        const bool legacyFl = isSpansionLegacyFlSeries(maskedId);
        ChipEntry c;
        c.category = ChipCategory::SpiFlash;
        c.vendor = vendorNameFromJedecId(maskedId);
        c.name = QStringLiteral("%1 SPI [%2]").arg(c.vendor, jedecHex);
        c.jedecId = maskedId;
        c.jedecIdHex = jedecHex;
        c.capacityBytes = decodedCap;
        c.pageSize = 256U;
        c.sectorSize = legacyFl ? 65536U : 4096U;
        c.blockSize = 65536U;
        c.fourByteMode = (c.capacityBytes > 16U * 1024U * 1024U);
        c.addrBytes = c.fourByteMode ? 4U : 3U;
        c.readOp = c.fourByteMode ? 0x13U : 0x03U;
        c.progOp = c.fourByteMode ? 0x12U : 0x02U;
        c.sectorEraseOp = legacyFl ? 0xD8U : (c.fourByteMode ? 0x21U : 0x20U);
        c.blockEraseOp = c.fourByteMode ? 0xDCU : 0xD8U;
        c.chipEraseOp = 0xC7U;
        c.wipTimeoutMs =
            (c.capacityBytes >= 64U * 1024U * 1024U) ? 200U : (c.fourByteMode ? 150U : 100U);
        return c;
    }

    return std::nullopt;
}

} // namespace CherryLink
