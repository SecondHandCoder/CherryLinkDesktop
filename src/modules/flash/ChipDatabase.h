#pragma once

#include "core/HardwareTypes.h"
#include "protocol/ProgrammerProtocol.h"

#include <QMetaType>
#include <QString>
#include <QStringList>
#include <QVector>
#include <cstdint>
#include <optional>

namespace CherryLink
{

enum class ChipCategory
{
    SpiFlash = 0,
    SpiEeprom,
    I2cEeprom,
    MicrowireEeprom
};

struct ChipEntry
{
    ChipCategory category = ChipCategory::SpiFlash;
    QString vendor;
    QString name;
    uint32_t capacityBytes = 0;
    uint16_t pageSize = 256;
    uint8_t addrBytes = 3;
    uint16_t writeDelayMs = 10;

    // SPI Flash fields
    uint32_t jedecId = 0;
    QString jedecIdHex;
    uint32_t sectorSize = 4096;
    uint32_t blockSize = 65536;
    uint8_t readOp = 0x03U;
    uint8_t progOp = 0x02U;
    uint8_t sectorEraseOp = 0x20U;
    uint8_t blockEraseOp = 0xD8U;
    uint8_t chipEraseOp = 0xC7U;
    bool fourByteMode = false;
    uint16_t wipTimeoutMs = 100;

    // I2C EEPROM fields
    uint8_t devAddr7b = 0x50U;
    uint8_t blkBits = 0;

    // Microwire EEPROM fields
    uint8_t addrBits = 8;
    bool org16Bit = true;

    bool isValid() const { return !name.isEmpty() && capacityBytes > 0U; }
    PinoutMode busPinoutMode() const;
    QString displayName() const;

    static QString formatCapacity(uint32_t bytes);
};

/**
 * @brief 本地 Flash / EEPROM 芯片参数数据库（加载 resources/db/chips_db.json）
 */
class ChipDatabase final
{
public:
    ChipDatabase() = default;

    bool loadDefault(QString *errorOut = nullptr);
    bool loadFromFile(const QString &filePath, QString *errorOut = nullptr);

    const QVector<ChipEntry> &allChips() const { return m_chips; }
    QVector<ChipEntry> chipsForBus(PinoutMode busMode) const;
    QStringList vendorsForBus(PinoutMode busMode) const;
    QVector<ChipEntry> filterChips(PinoutMode busMode,
                                   const QString &vendor = QString(),
                                   const QString &keyword = QString()) const;
    const ChipEntry *findByJedecId(uint32_t jedecId) const;
    const ChipEntry *findByName(const QString &name) const;

    static QString vendorNameFromJedecId(uint32_t jedecId);
    static std::optional<ChipEntry> synthesizeSpiChip(
        uint32_t jedecId,
        const ProgrammerProtocol::SfdpInfo &sfdp,
        const ChipEntry *dbMatch = nullptr);

    int countByCategory(ChipCategory cat) const;

private:
    QVector<ChipEntry> m_chips;
};

} // namespace CherryLink

Q_DECLARE_METATYPE(CherryLink::ChipCategory)
Q_DECLARE_METATYPE(CherryLink::ChipEntry)
