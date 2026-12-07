#pragma once

#include <QByteArray>
#include <QMetaType>
#include <QString>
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
        SubMwCrc32 = 0x34U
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
        ErrUnsup = 0x08U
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
    static uint8_t spiSr1ProtectMask(uint8_t manufacturerId);
    static bool isSpiStatusProtected(uint8_t manufacturerId, uint8_t sr1,
                                     uint8_t sr2 = 0U, bool sr2Valid = false);
    static bool spiUnlockProtection(UsbBulkTransport &transport,
                                    uint8_t manufacturerId = 0U,
                                    bool *wasProtectedOut = nullptr,
                                    uint8_t *sr1BeforeOut = nullptr,
                                    uint8_t *sr2BeforeOut = nullptr,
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

    // 24xx I2C
    static bool i2cProbe(UsbBulkTransport &transport, uint8_t dev7b, bool &ackedOut,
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
};

} // namespace CherryLink

Q_DECLARE_METATYPE(CherryLink::ProgrammerProtocol::SfdpInfo)
