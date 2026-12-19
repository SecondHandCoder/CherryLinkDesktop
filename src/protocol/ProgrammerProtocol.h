#pragma once

#include <QByteArray>
#include <QMetaType>
#include <QString>
#include <QVector>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>

namespace CherryLink
{
class UsbBulkTransport;

/**
 * @brief CMSIS-DAP Vendor2 (0x82) 模块 3 编程器协议（严格对齐 PROTOCOL.md §4.3）
 */
class ProgrammerProtocol final
{
public:
    struct SfdpInfo
    {
        bool valid = false;
        uint8_t majorRev = 0;
        uint8_t minorRev = 0;
        uint32_t capacityBytes = 0;
        uint16_t pageSize = 256;
        uint32_t sectorSize = 4096;
        uint8_t sectorEraseOp = 0x20U;
        uint32_t blockSize = 65536;
        uint8_t blockEraseOp = 0xD8U;
        uint8_t addrBytes = 3;
        bool fourByteMode = false;
        bool has4Bait = false;
        uint8_t read4BOp = 0x13U;
        uint8_t prog4BOp = 0x12U;
        uint8_t sectorErase4BOp = 0x21U;
        uint8_t blockErase4BOp = 0xDCU;
        bool supportsNative4BRead = false;
        bool supportsNative4BProg = false;
        bool supportsNative4BSectorErase = false;
        bool supportsNative4BBlockErase = false;
        uint8_t qer = 0xFFU; // JESD216 BFPT DWORD 15 bits [22:20]; 0xFF = unknown
    };

    struct SpiStatusRegInfo
    {
        uint32_t jedecId = 0U;
        uint8_t sfdpQer = 0xFFU;
        uint8_t sr1 = 0U;
        uint8_t sr2 = 0U;
        uint8_t sr3 = 0U;
        bool sr1Valid = false;
        bool sr2Valid = false;
        bool sr3Valid = false;
        bool qeSupported = false;
        bool qeInSr1Bit6 = false;
        bool qeEnabled = false;
        bool isProtected = false;
    };
    static constexpr uint8_t kVendorCmdProg = 0x82U;
    static constexpr uint8_t kCmdTransferAbort = 0x07U;

    enum SubCmd : uint8_t
    {
        SubGetInfo = 0x00U,
        SubEnter = 0x01U,
        SubExit = 0x02U,
        SubSetPin = 0x03U,

        SubSpiXfer = 0x10U,
        SubSpiReadStream = 0x11U,
        SubSpiWriteStream = 0x12U,
        SubSpiErase = 0x13U,
        SubSpiCrc32 = 0x14U,

        SubI2cXfer = 0x20U,
        SubI2cRead = 0x21U,
        SubI2cWrite = 0x22U,
        SubI2cCrc32 = 0x23U,

        SubMwCmd = 0x30U,
        SubMwRead = 0x31U,
        SubMwWrite = 0x32U,
        SubMwErase = 0x33U,
        SubMwCrc32 = 0x34U,

        SubIsdXfer = 0x30U,
        SubIsdReadStream = 0x31U,
        SubIsdWriteStream = 0x32U,
        SubIsdCrc32 = 0x33U,
        SubIsdWaitStatus = 0x34U
    };

    enum ProgStatus : uint8_t
    {
        Ok = 0x00U,
        ErrState = 0x01U,
        ErrParam = 0x02U,
        ErrNoMem = 0x03U,
        ErrTimeout = 0x04U,
        ErrNack = 0x05U,
        ErrAbort = 0x06U,
        ErrUsb = 0x07U,
        ErrUnsup = 0x08U,
        ErrChip = 0x09U
    };

    enum ProgCapBits : uint32_t
    {
        ProgCapSpi = (1U << 0),
        ProgCapI2c = (1U << 1),
        ProgCapIsd2360 = (1U << 2),
        ProgCapResetPin = (1U << 3),
        ProgCapCrc32 = (1U << 4),
        ProgCapStream = (1U << 5)
    };

    enum IsdFlag : uint8_t
    {
        IsdFlagNone = 0U,
        IsdFlagKeepCs = (1U << 0),
        IsdFlagWaitRdy = (1U << 1),
        IsdFlagFlowDelay = (1U << 2),
        IsdFlagCheckMisoInt = (1U << 3)
    };

    struct IsdChipId
    {
        uint8_t partId = 0;
        uint8_t manId = 0;
        uint8_t memType = 0;
        uint8_t devId = 0;
        uint8_t statusByte = 0;
        QString modelName;
        uint32_t flashSizeBytes = 0;
    };

    struct BufferDiffEntry
    {
        uint32_t offset = 0U;
        uint8_t a = 0U;
        uint8_t b = 0U;
        bool aValid = false;
        bool bValid = false;
    };

    enum MwOp : uint8_t
    {
        MwEwen = 0U,
        MwEwds = 1U,
        MwEral = 2U,
        MwWral = 3U
    };

    using ProgressCb = std::function<void(uint32_t done, uint32_t total)>;

    static QString statusToString(uint8_t status);

    // IEEE 802.3 CRC-32 (reflected poly 0xEDB88320, matches firmware 0x14/0x23/0x34)
    static uint32_t updateIeeeCrc32(uint32_t runningCrc, const uint8_t *data, size_t len);
    static uint32_t calcIeeeCrc32(const uint8_t *data, size_t len);
    static uint32_t calcConstantByteIeeeCrc32(uint32_t totalLen, uint8_t fillByte = 0xFFU);
    static uint32_t calcByteSum32(const uint8_t *data, size_t len);
    static uint32_t diffBuffers(const QByteArray &a, const QByteArray &b,
                                QVector<BufferDiffEntry> &entriesOut,
                                uint32_t maxEntries = 2048U);

    // Pure request packet builders (exact packed layout per PROTOCOL.md)
    static QByteArray buildSetPinReq(uint8_t pinMask, uint8_t pinVal);
    static QByteArray buildSpiXferReq(uint8_t flags, const QByteArray &txData, uint16_t rxLen);
    static QByteArray buildSpiReadStreamReq(uint8_t readOp, uint8_t addrBytes, uint8_t dummyBytes,
                                            uint32_t addr, uint32_t totalLen);
    static QByteArray buildSpiWriteStreamReq(uint8_t progOp, uint8_t addrBytes, uint16_t pageSize,
                                             uint16_t wipTimeoutMs, uint32_t addr,
                                             uint32_t totalLen);
    static QByteArray buildSpiEraseReq(uint8_t eraseOp, uint8_t addrBytes, uint32_t addr,
                                       uint32_t timeoutMs);
    static QByteArray buildSpiCrc32Req(uint8_t readOp, uint8_t addrBytes, uint8_t dummyBytes,
                                       uint32_t addr, uint32_t totalLen);
    static QByteArray buildI2cXferReq(uint8_t dev7b, const QByteArray &txData, uint16_t rxLen);
    static QByteArray buildI2cReadReq(uint8_t dev7b, uint8_t addrBytes, uint8_t blkBits,
                                      uint32_t memAddr, uint16_t len);
    static QByteArray buildI2cWriteReq(uint8_t dev7b, uint8_t addrBytes, uint8_t blkBits,
                                       uint16_t pageSize, uint16_t ackTimeoutMs,
                                       uint32_t memAddr, const QByteArray &data);
    static QByteArray buildI2cCrc32Req(uint8_t dev7b, uint8_t addrBytes, uint8_t blkBits,
                                       uint32_t memAddr, uint32_t totalLen);
    static QByteArray buildMwCmdReq(uint8_t addrBits, bool org16Bit, uint8_t op, uint16_t data,
                                    uint16_t timeoutMs);
    static QByteArray buildMwReadReq(uint8_t addrBits, bool org16Bit, uint16_t startAddr,
                                     uint16_t count);
    static QByteArray buildMwWriteReq(uint8_t addrBits, bool org16Bit, uint16_t startAddr,
                                      uint16_t count, uint16_t timeoutMs, const QByteArray &data);
    static QByteArray buildMwEraseReq(uint8_t addrBits, uint16_t addr, uint16_t timeoutMs);
    static QByteArray buildMwCrc32Req(uint8_t addrBits, bool org16Bit, uint16_t startAddr,
                                      uint16_t count);

    static QByteArray buildIsdXferReq(uint8_t flags, const QByteArray &txData);
    static QByteArray buildIsdReadStreamReq(uint8_t opcode, uint8_t addrBytes, uint8_t flags,
                                            uint16_t addrDelayUs, uint16_t timeoutMs,
                                            uint32_t addr, uint32_t totalLen);
    static QByteArray buildIsdWriteStreamReq(uint8_t opcode, uint8_t addrBytes, uint8_t flags,
                                             uint16_t byteDelayUs, uint16_t timeoutMs,
                                             uint32_t addr, uint32_t totalLen);
    static QByteArray buildIsdCrc32Req(uint8_t opcode, uint8_t addrBytes, uint8_t flags,
                                       uint16_t addrDelayUs, uint16_t timeoutMs,
                                       uint32_t addr, uint32_t totalLen);
    static QByteArray buildIsdWaitStatusReq(uint8_t pollCmd, uint8_t mask, uint8_t expect,
                                            uint32_t timeoutMs);

    // Control
    static bool sendAbort(UsbBulkTransport &transport);
    static bool setPin(UsbBulkTransport &transport, uint8_t pinMask, uint8_t pinVal,
                       QString *errorOut = nullptr);

    // 25/95 SPI
    static bool spiXfer(UsbBulkTransport &transport, bool keepCs, const QByteArray &txData,
                        uint16_t rxLen, QByteArray &rxOut, QString *errorOut = nullptr);
    static bool spiRecoverAndWake(UsbBulkTransport &transport, QString *errorOut = nullptr);
    static bool spiReadJedecId(UsbBulkTransport &transport, uint32_t &jedecIdOut,
                               QString *errorOut = nullptr);
    static bool spiReadRems(UsbBulkTransport &transport, uint16_t &remsOut,
                            QString *errorOut = nullptr);
    static bool spiReadStatusReg(UsbBulkTransport &transport, uint8_t cmd, uint8_t &srOut,
                                 QString *errorOut = nullptr);
    static bool spiHasQeInSr1Bit6(uint8_t manufacturerId, uint8_t sfdpQer = 0xFFU);
    static uint8_t spiSr1ProtectMask(uint8_t manufacturerId, uint8_t sfdpQer = 0xFFU);
    static bool isSpiStatusProtected(uint8_t manufacturerId, uint8_t sr1,
                                     uint8_t sr2 = 0U, bool sr2Valid = false,
                                     uint8_t sfdpQer = 0xFFU);
    static void spiDecodeStatusInfo(uint32_t jedecId, uint8_t sfdpQer,
                                    uint8_t sr1, bool sr1Valid,
                                    uint8_t sr2, bool sr2Valid,
                                    uint8_t sr3, bool sr3Valid,
                                    SpiStatusRegInfo &out);
    static bool spiReadStatusAll(UsbBulkTransport &transport, SpiStatusRegInfo &infoOut,
                                 QString *errorOut = nullptr);
    static bool spiWriteStatusRegs(UsbBulkTransport &transport,
                                   uint8_t manufacturerId,
                                   uint8_t sfdpQer,
                                   bool writeSr1, uint8_t targetSr1,
                                   bool writeSr2, uint8_t targetSr2,
                                   bool writeSr3, uint8_t targetSr3,
                                   bool volatileOnly,
                                   SpiStatusRegInfo *readbackOut = nullptr,
                                   QString *errorOut = nullptr);
    static bool spiUnlockProtection(UsbBulkTransport &transport,
                                    uint8_t manufacturerId = 0U,
                                    bool *wasProtectedOut = nullptr,
                                    uint8_t *sr1BeforeOut = nullptr,
                                    uint8_t *sr2BeforeOut = nullptr,
                                    uint8_t sfdpQer = 0xFFU,
                                    QString *errorOut = nullptr);
    static bool parseSfdpTables(const QByteArray &headerAndParamHeaders,
                                const QByteArray &bfptData,
                                SfdpInfo &outInfo,
                                QString *errorOut = nullptr,
                                const QByteArray &fourBaitData = QByteArray());
    static bool spiReadSfdp(UsbBulkTransport &transport,
                            SfdpInfo &outInfo,
                            QString *errorOut = nullptr);
    static bool spiEnter4ByteMode(UsbBulkTransport &transport, bool enter,
                                  QString *errorOut = nullptr);
    static bool spiReadStream(UsbBulkTransport &transport, uint8_t readOp, uint8_t addrBytes,
                              uint8_t dummyBytes, uint32_t addr, uint32_t totalLen,
                              QByteArray &dataOut, uint32_t *deviceCrcOut = nullptr,
                              const ProgressCb &progress = {},
                              const std::atomic_bool *abortFlag = nullptr,
                              QString *errorOut = nullptr);
    static bool spiWriteStream(UsbBulkTransport &transport, uint8_t progOp, uint8_t addrBytes,
                               uint16_t pageSize, uint16_t wipTimeoutMs, uint32_t addr,
                               const QByteArray &data, uint32_t *deviceCrcOut = nullptr,
                               const ProgressCb &progress = {},
                               const std::atomic_bool *abortFlag = nullptr,
                               QString *errorOut = nullptr);
    static bool spiErase(UsbBulkTransport &transport, uint8_t eraseOp, uint8_t addrBytes,
                         uint32_t addr, uint32_t timeoutMs, QString *errorOut = nullptr);
    static int calcSpiCrcTimeoutMs(uint32_t totalLen, uint32_t clkHz);
    static bool spiCrc32(UsbBulkTransport &transport, uint8_t readOp, uint8_t addrBytes,
                         uint8_t dummyBytes, uint32_t addr, uint32_t totalLen,
                         uint32_t &crcOut, QString *errorOut = nullptr, int timeoutMs = 60000);
    static uint32_t spiSecurityRegAddr(uint8_t regIndex);
    static bool spiReadUniqueId(UsbBulkTransport &transport, QByteArray &uidOut,
                                QString *errorOut = nullptr);
    static bool spiReadSecurityReg(UsbBulkTransport &transport, uint8_t regIndex, uint16_t len,
                                   QByteArray &dataOut, QString *errorOut = nullptr);
    static bool spiEraseSecurityReg(UsbBulkTransport &transport, uint8_t regIndex,
                                    QString *errorOut = nullptr);
    static bool spiWriteSecurityReg(UsbBulkTransport &transport, uint8_t regIndex,
                                    const QByteArray &data, QString *errorOut = nullptr);

    // 24xx I2C
    static bool i2cXfer(UsbBulkTransport &transport, uint8_t dev7b, const QByteArray &txData,
                        uint16_t rxLen, QByteArray &rxOut, QString *errorOut = nullptr);
    static bool i2cProbe(UsbBulkTransport &transport, uint8_t dev7b, bool &ackedOut,
                         QString *errorOut = nullptr);
    static bool i2cScanBus(UsbBulkTransport &transport, QVector<uint8_t> &ackedAddrsOut,
                           QString *errorOut = nullptr);
    static bool i2cReadRange(UsbBulkTransport &transport, uint8_t dev7b, uint8_t addrBytes,
                             uint8_t blkBits, uint32_t memAddr, uint32_t totalLen,
                             QByteArray &dataOut, const ProgressCb &progress = {},
                             const std::atomic_bool *abortFlag = nullptr,
                             QString *errorOut = nullptr);
    static bool i2cWriteRange(UsbBulkTransport &transport, uint8_t dev7b, uint8_t addrBytes,
                              uint8_t blkBits, uint16_t pageSize, uint16_t ackTimeoutMs,
                              uint32_t memAddr, const QByteArray &data,
                              const ProgressCb &progress = {},
                              const std::atomic_bool *abortFlag = nullptr,
                              QString *errorOut = nullptr);
    static bool i2cCrc32(UsbBulkTransport &transport, uint8_t dev7b, uint8_t addrBytes,
                         uint8_t blkBits, uint32_t memAddr, uint32_t totalLen,
                         uint32_t &crcOut, QString *errorOut = nullptr);

    // 93xx Microwire
    static bool mwCmd(UsbBulkTransport &transport, uint8_t addrBits, bool org16Bit, MwOp op,
                      uint16_t data = 0, uint16_t timeoutMs = 0, QString *errorOut = nullptr);
    static bool mwReadRange(UsbBulkTransport &transport, uint8_t addrBits, bool org16Bit,
                            uint32_t totalBytes, QByteArray &dataOut,
                            const ProgressCb &progress = {},
                            const std::atomic_bool *abortFlag = nullptr,
                            QString *errorOut = nullptr);
    static bool mwWriteRange(UsbBulkTransport &transport, uint8_t addrBits, bool org16Bit,
                             uint16_t timeoutMs, const QByteArray &data,
                             const ProgressCb &progress = {},
                             const std::atomic_bool *abortFlag = nullptr,
                             QString *errorOut = nullptr);
    static bool mwEraseAll(UsbBulkTransport &transport, uint8_t addrBits, bool org16Bit,
                           uint16_t timeoutMs = 100, QString *errorOut = nullptr);
    static bool mwCrc32(UsbBulkTransport &transport, uint8_t addrBits, bool org16Bit,
                        uint16_t startAddr, uint16_t count, uint32_t &crcOut,
                        QString *errorOut = nullptr);

    // ISD2360 Voice IC operations (PROG_BUS_ISD2360 = 3)
    static bool isdXfer(UsbBulkTransport &transport, uint8_t flags, const QByteArray &txData,
                        QByteArray &rxDataOut, uint8_t *rdyPinOut = nullptr,
                        QString *errorOut = nullptr, int timeoutMs = 2000);
    static bool isdWaitStatus(UsbBulkTransport &transport, uint8_t mask, uint8_t expect,
                              uint32_t timeoutMs, uint8_t *isdStatusOut = nullptr,
                              uint8_t pollCmd = 0x40U, QString *errorOut = nullptr);
    static bool isdReadStatus(UsbBulkTransport &transport, uint8_t &statusByteOut,
                              uint8_t *rdyPinOut = nullptr, QString *errorOut = nullptr);
    static bool isdReadInt(UsbBulkTransport &transport, uint8_t &statusOut, uint8_t &intOut,
                           QString *errorOut = nullptr);
    static bool isdSimpleCmd(UsbBulkTransport &transport, uint8_t cmd, bool waitRdy = true,
                             QString *errorOut = nullptr);
    static bool isdStopAndWaitIdle(UsbBulkTransport &transport, uint32_t timeoutMs = 1000,
                                     QString *errorOut = nullptr);
    static bool isdPowerUpAndInit(UsbBulkTransport &transport, bool useHardwareRdy,
                                  QString *errorOut = nullptr);
    static bool isdReadId(UsbBulkTransport &transport, IsdChipId &idOut, bool waitRdy = true,
                          QString *errorOut = nullptr);
    static bool isdChipErase(UsbBulkTransport &transport, uint32_t timeoutMs = 15000,
                             QString *errorOut = nullptr);
    static bool isdEraseRange(UsbBulkTransport &transport, uint32_t startAddr, uint32_t endAddr,
                              uint32_t timeoutMs = 10000, QString *errorOut = nullptr);
    static bool isdReadCfgReg(UsbBulkTransport &transport, uint8_t regAddr, uint8_t len,
                              QByteArray &valsOut, bool waitRdy = true,
                              QString *errorOut = nullptr);
    static bool isdWriteCfgReg(UsbBulkTransport &transport, uint8_t regAddr,
                               const QByteArray &vals, bool waitRdy = true,
                               QString *errorOut = nullptr);
    static bool isdEnableRdyPin(UsbBulkTransport &transport, QString *errorOut = nullptr);
    static bool isdPlayVp(UsbBulkTransport &transport, uint16_t vpIndex, bool waitRdy = true,
                          QString *errorOut = nullptr);
    static bool isdExeVm(UsbBulkTransport &transport, uint16_t vmIndex, bool waitRdy = true,
                         QString *errorOut = nullptr);
    static bool isdReadStream(UsbBulkTransport &transport, uint8_t flags, uint16_t addrDelayUs,
                              uint16_t timeoutMs, uint32_t addr, uint32_t totalLen,
                              QByteArray &dataOut, uint32_t *deviceCrcOut = nullptr,
                              const ProgressCb &progress = {},
                              const std::atomic_bool *abortFlag = nullptr,
                              QString *errorOut = nullptr);
    static bool isdWriteStream(UsbBulkTransport &transport, uint8_t flags, uint16_t byteDelayUs,
                               uint16_t timeoutMs, uint32_t addr, const QByteArray &data,
                               uint32_t *deviceCrcOut = nullptr, const ProgressCb &progress = {},
                               const std::atomic_bool *abortFlag = nullptr,
                               QString *errorOut = nullptr);
    static bool isdVerifyCrc32(UsbBulkTransport &transport, uint8_t flags, uint16_t addrDelayUs,
                               uint16_t timeoutMs, uint32_t addr, uint32_t totalLen,
                               uint32_t &crcOut, uint8_t *isdStatusOut = nullptr,
                               QString *errorOut = nullptr);
};

} // namespace CherryLink

Q_DECLARE_METATYPE(CherryLink::ProgrammerProtocol::SfdpInfo)
