#include "protocol/ProgrammerProtocol.h"

#include "transport/UsbBulkTransport.h"

#include <QElapsedTimer>
#include <QThread>
#include <cstring>

namespace CherryLink
{
namespace
{

void appendU16Le(QByteArray &buf, uint16_t v)
{
    buf.append(static_cast<char>(v & 0xFFU));
    buf.append(static_cast<char>((v >> 8) & 0xFFU));
}

void appendU32Le(QByteArray &buf, uint32_t v)
{
    buf.append(static_cast<char>(v & 0xFFU));
    buf.append(static_cast<char>((v >> 8) & 0xFFU));
    buf.append(static_cast<char>((v >> 16) & 0xFFU));
    buf.append(static_cast<char>((v >> 24) & 0xFFU));
}

uint16_t readU16Le(const QByteArray &buf, int offset)
{
    return static_cast<uint16_t>(static_cast<uint8_t>(buf[offset])) |
           (static_cast<uint16_t>(static_cast<uint8_t>(buf[offset + 1])) << 8);
}

uint32_t readU32Le(const QByteArray &buf, int offset)
{
    return static_cast<uint32_t>(static_cast<uint8_t>(buf[offset])) |
           (static_cast<uint32_t>(static_cast<uint8_t>(buf[offset + 1])) << 8) |
           (static_cast<uint32_t>(static_cast<uint8_t>(buf[offset + 2])) << 16) |
           (static_cast<uint32_t>(static_cast<uint8_t>(buf[offset + 3])) << 24);
}

bool checkProgReplyHeader(const QByteArray &resp, uint8_t expectedSub, int minLen,
                          QString *errorOut)
{
    if (resp.size() < minLen)
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("Short programmer response (sub=0x%1, len=%2)")
                            .arg(expectedSub, 2, 16, QLatin1Char('0'))
                            .arg(resp.size());
        }
        return false;
    }
    if (static_cast<uint8_t>(resp[0]) != ProgrammerProtocol::kVendorCmdProg ||
        static_cast<uint8_t>(resp[1]) != expectedSub)
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("Unexpected programmer response header (0x%1 0x%2)")
                            .arg(static_cast<uint8_t>(resp[0]), 2, 16, QLatin1Char('0'))
                            .arg(static_cast<uint8_t>(resp[1]), 2, 16, QLatin1Char('0'));
        }
        return false;
    }
    const uint8_t status = static_cast<uint8_t>(resp[2]);
    if (status != ProgrammerProtocol::Ok)
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("Programmer error 0x%1 (%2)")
                            .arg(status, 2, 16, QLatin1Char('0'))
                            .arg(ProgrammerProtocol::statusToString(status));
        }
        return false;
    }
    return true;
}

QByteArray buildIsdStreamReq(uint8_t subCmd, uint8_t opcode, uint8_t addrBytes,
                               uint8_t flags, uint16_t delayUs, uint16_t timeoutMs,
                               uint32_t addr, uint32_t totalLen)
{
    QByteArray req;
    req.reserve(17);
    req.append(static_cast<char>(ProgrammerProtocol::kVendorCmdProg));
    req.append(static_cast<char>(subCmd));
    req.append(static_cast<char>(opcode));
    req.append(static_cast<char>(addrBytes));
    req.append(static_cast<char>(flags));
    appendU16Le(req, delayUs);
    appendU16Le(req, timeoutMs);
    appendU32Le(req, addr);
    appendU32Le(req, totalLen);
    return req;
}

bool isAborted(const std::atomic_bool *flag)
{
    return flag && flag->load();
}

} // namespace

QString ProgrammerProtocol::statusToString(uint8_t status)
{
    switch (status)
    {
    case Ok:
        return QStringLiteral("OK");
    case ErrState:
        return QStringLiteral("PROG_STATUS_ERR_STATE (Invalid bus state)");
    case ErrParam:
        return QStringLiteral("PROG_STATUS_ERR_PARAM (Parameter out of range)");
    case ErrNoMem:
        return QStringLiteral("PROG_STATUS_ERR_NO_MEM (MCU 4KB buffer alloc failed)");
    case ErrTimeout:
        return QStringLiteral("PROG_STATUS_ERR_TIMEOUT (Target device timeout)");
    case ErrNack:
        return QStringLiteral("PROG_STATUS_ERR_NACK (I2C NACK - check pull-ups/address)");
    case ErrAbort:
        return QStringLiteral("PROG_STATUS_ERR_ABORT (Aborted)");
    case ErrUsb:
        return QStringLiteral("PROG_STATUS_ERR_USB (USB stream framing error)");
    case ErrUnsup:
        return QStringLiteral("PROG_STATUS_ERR_UNSUP (Unsupported command)");
    case ErrChip:
        return QStringLiteral("PROG_STATUS_ERR_CHIP (ISD2360 INT error latched)");
    default:
        return QStringLiteral("Unknown status");
    }
}

uint32_t ProgrammerProtocol::updateIeeeCrc32(uint32_t runningCrc, const uint8_t *data, size_t len)
{
    uint32_t crc = ~runningCrc;
    for (size_t i = 0; i < len; ++i)
    {
        crc ^= static_cast<uint32_t>(data[i]);
        for (int b = 0; b < 8; ++b)
        {
            crc = (crc & 1U) ? ((crc >> 1) ^ 0xEDB88320U) : (crc >> 1);
        }
    }
    return ~crc;
}

uint32_t ProgrammerProtocol::calcIeeeCrc32(const uint8_t *data, size_t len)
{
    if (!data || len == 0U)
    {
        return 0U;
    }
    return updateIeeeCrc32(0U, data, len);
}

uint32_t ProgrammerProtocol::calcConstantByteIeeeCrc32(uint32_t totalLen, uint8_t fillByte)
{
    if (totalLen == 0U)
    {
        return 0U;
    }
    uint8_t chunk[4096];
    std::memset(chunk, fillByte, sizeof(chunk));

    uint32_t crc = 0U;
    uint32_t remaining = totalLen;
    while (remaining > 0U)
    {
        const uint32_t n = (remaining > sizeof(chunk)) ? static_cast<uint32_t>(sizeof(chunk))
                                                       : remaining;
        crc = updateIeeeCrc32(crc, chunk, n);
        remaining -= n;
    }
    return crc;
}

uint32_t ProgrammerProtocol::calcByteSum32(const uint8_t *data, size_t len)
{
    if (!data || len == 0U)
    {
        return 0U;
    }
    uint32_t sum = 0U;
    for (size_t i = 0; i < len; ++i)
    {
        sum += static_cast<uint32_t>(data[i]);
    }
    return sum;
}

uint32_t ProgrammerProtocol::diffBuffers(const QByteArray &a, const QByteArray &b,
                                           QVector<BufferDiffEntry> &entriesOut,
                                           uint32_t maxEntries)
{
    entriesOut.clear();
    const uint32_t nA = static_cast<uint32_t>(a.size());
    const uint32_t nB = static_cast<uint32_t>(b.size());
    const uint32_t maxLen = qMax(nA, nB);
    uint32_t totalDiff = 0U;

    for (uint32_t i = 0U; i < maxLen; ++i)
    {
        const bool va = (i < nA);
        const bool vb = (i < nB);
        const uint8_t ba = va ? static_cast<uint8_t>(a.at(static_cast<int>(i))) : 0U;
        const uint8_t bb = vb ? static_cast<uint8_t>(b.at(static_cast<int>(i))) : 0U;
        if (!va || !vb || ba != bb)
        {
            ++totalDiff;
            if (static_cast<uint32_t>(entriesOut.size()) < maxEntries)
            {
                BufferDiffEntry e;
                e.offset = i;
                e.a = ba;
                e.b = bb;
                e.aValid = va;
                e.bValid = vb;
                entriesOut.push_back(e);
            }
        }
    }
    return totalDiff;
}

QByteArray ProgrammerProtocol::buildSetPinReq(uint8_t pinMask, uint8_t pinVal)
{
    QByteArray req;
    req.reserve(4);
    req.append(static_cast<char>(kVendorCmdProg));
    req.append(static_cast<char>(SubSetPin));
    req.append(static_cast<char>(pinMask));
    req.append(static_cast<char>(pinVal));
    return req;
}

QByteArray ProgrammerProtocol::buildSpiXferReq(uint8_t flags, const QByteArray &txData,
                                               uint16_t rxLen)
{
    QByteArray req;
    req.reserve(7 + txData.size());
    req.append(static_cast<char>(kVendorCmdProg));
    req.append(static_cast<char>(SubSpiXfer));
    req.append(static_cast<char>(flags));
    appendU16Le(req, static_cast<uint16_t>(txData.size()));
    appendU16Le(req, rxLen);
    req.append(txData);
    return req;
}

QByteArray ProgrammerProtocol::buildSpiReadStreamReq(uint8_t readOp, uint8_t addrBytes,
                                                     uint8_t dummyBytes, uint32_t addr,
                                                     uint32_t totalLen)
{
    QByteArray req;
    req.reserve(14);
    req.append(static_cast<char>(kVendorCmdProg));
    req.append(static_cast<char>(SubSpiReadStream));
    req.append(static_cast<char>(readOp));
    req.append(static_cast<char>(addrBytes));
    req.append(static_cast<char>(dummyBytes));
    req.append(static_cast<char>(0x00)); // reserved [5]
    appendU32Le(req, addr);
    appendU32Le(req, totalLen);
    return req;
}

QByteArray ProgrammerProtocol::buildSpiWriteStreamReq(uint8_t progOp, uint8_t addrBytes,
                                                      uint16_t pageSize, uint16_t wipTimeoutMs,
                                                      uint32_t addr, uint32_t totalLen)
{
    QByteArray req;
    req.reserve(17);
    req.append(static_cast<char>(kVendorCmdProg));
    req.append(static_cast<char>(SubSpiWriteStream));
    req.append(static_cast<char>(progOp));
    req.append(static_cast<char>(addrBytes));
    req.append(static_cast<char>(0x00)); // reserved [4]
    appendU16Le(req, pageSize);
    appendU16Le(req, wipTimeoutMs);
    appendU32Le(req, addr);
    appendU32Le(req, totalLen);
    return req;
}

QByteArray ProgrammerProtocol::buildSpiEraseReq(uint8_t eraseOp, uint8_t addrBytes, uint32_t addr,
                                                uint32_t timeoutMs)
{
    QByteArray req;
    req.reserve(12);
    req.append(static_cast<char>(kVendorCmdProg));
    req.append(static_cast<char>(SubSpiErase));
    req.append(static_cast<char>(eraseOp));
    req.append(static_cast<char>(addrBytes));
    appendU32Le(req, addr);
    appendU32Le(req, timeoutMs);
    return req;
}

QByteArray ProgrammerProtocol::buildSpiCrc32Req(uint8_t readOp, uint8_t addrBytes,
                                                uint8_t dummyBytes, uint32_t addr,
                                                uint32_t totalLen)
{
    QByteArray req;
    req.reserve(14);
    req.append(static_cast<char>(kVendorCmdProg));
    req.append(static_cast<char>(SubSpiCrc32));
    req.append(static_cast<char>(readOp));
    req.append(static_cast<char>(addrBytes));
    req.append(static_cast<char>(dummyBytes));
    req.append(static_cast<char>(0x00)); // reserved [5]
    appendU32Le(req, addr);
    appendU32Le(req, totalLen);
    return req;
}

QByteArray ProgrammerProtocol::buildI2cXferReq(uint8_t dev7b, const QByteArray &txData,
                                               uint16_t rxLen)
{
    QByteArray req;
    req.reserve(7 + txData.size());
    req.append(static_cast<char>(kVendorCmdProg));
    req.append(static_cast<char>(SubI2cXfer));
    req.append(static_cast<char>(dev7b & 0x7FU));
    appendU16Le(req, static_cast<uint16_t>(txData.size()));
    appendU16Le(req, rxLen);
    req.append(txData);
    return req;
}

QByteArray ProgrammerProtocol::buildI2cReadReq(uint8_t dev7b, uint8_t addrBytes, uint8_t blkBits,
                                               uint32_t memAddr, uint16_t len)
{
    QByteArray req;
    req.reserve(12);
    req.append(static_cast<char>(kVendorCmdProg));
    req.append(static_cast<char>(SubI2cRead));
    req.append(static_cast<char>(dev7b & 0x7FU));
    req.append(static_cast<char>(addrBytes));
    req.append(static_cast<char>(blkBits));
    req.append(static_cast<char>(0x00)); // reserved [5]
    appendU32Le(req, memAddr);
    appendU16Le(req, len);
    return req;
}

QByteArray ProgrammerProtocol::buildI2cWriteReq(uint8_t dev7b, uint8_t addrBytes, uint8_t blkBits,
                                                uint16_t pageSize, uint16_t ackTimeoutMs,
                                                uint32_t memAddr, const QByteArray &data)
{
    QByteArray req;
    req.reserve(16 + data.size());
    req.append(static_cast<char>(kVendorCmdProg));
    req.append(static_cast<char>(SubI2cWrite));
    req.append(static_cast<char>(dev7b & 0x7FU));
    req.append(static_cast<char>(addrBytes));
    req.append(static_cast<char>(blkBits));
    req.append(static_cast<char>(0x00)); // reserved [5]
    appendU16Le(req, pageSize);
    appendU16Le(req, ackTimeoutMs);
    appendU32Le(req, memAddr);
    appendU16Le(req, static_cast<uint16_t>(data.size()));
    req.append(data);
    return req;
}

QByteArray ProgrammerProtocol::buildI2cCrc32Req(uint8_t dev7b, uint8_t addrBytes, uint8_t blkBits,
                                                uint32_t memAddr, uint32_t totalLen)
{
    QByteArray req;
    req.reserve(14);
    req.append(static_cast<char>(kVendorCmdProg));
    req.append(static_cast<char>(SubI2cCrc32));
    req.append(static_cast<char>(dev7b & 0x7FU));
    req.append(static_cast<char>(addrBytes));
    req.append(static_cast<char>(blkBits));
    req.append(static_cast<char>(0x00)); // reserved [5]
    appendU32Le(req, memAddr);
    appendU32Le(req, totalLen);
    return req;
}

QByteArray ProgrammerProtocol::buildMwCmdReq(uint8_t addrBits, bool org16Bit, uint8_t op,
                                             uint16_t data, uint16_t timeoutMs)
{
    QByteArray req;
    req.reserve(10);
    req.append(static_cast<char>(kVendorCmdProg));
    req.append(static_cast<char>(SubMwCmd));
    req.append(static_cast<char>(addrBits));
    req.append(static_cast<char>(org16Bit ? 1 : 0));
    req.append(static_cast<char>(op));
    req.append(static_cast<char>(0x00)); // reserved [5]
    appendU16Le(req, data);
    appendU16Le(req, timeoutMs);
    return req;
}

QByteArray ProgrammerProtocol::buildMwReadReq(uint8_t addrBits, bool org16Bit, uint16_t startAddr,
                                              uint16_t count)
{
    QByteArray req;
    req.reserve(8);
    req.append(static_cast<char>(kVendorCmdProg));
    req.append(static_cast<char>(SubMwRead));
    req.append(static_cast<char>(addrBits));
    req.append(static_cast<char>(org16Bit ? 1 : 0));
    appendU16Le(req, startAddr);
    appendU16Le(req, count);
    return req;
}

QByteArray ProgrammerProtocol::buildMwWriteReq(uint8_t addrBits, bool org16Bit, uint16_t startAddr,
                                               uint16_t count, uint16_t timeoutMs,
                                               const QByteArray &data)
{
    QByteArray req;
    req.reserve(10 + data.size());
    req.append(static_cast<char>(kVendorCmdProg));
    req.append(static_cast<char>(SubMwWrite));
    req.append(static_cast<char>(addrBits));
    req.append(static_cast<char>(org16Bit ? 1 : 0));
    appendU16Le(req, startAddr);
    appendU16Le(req, count);
    appendU16Le(req, timeoutMs);
    req.append(data);
    return req;
}

QByteArray ProgrammerProtocol::buildMwEraseReq(uint8_t addrBits, uint16_t addr, uint16_t timeoutMs)
{
    QByteArray req;
    req.reserve(8);
    req.append(static_cast<char>(kVendorCmdProg));
    req.append(static_cast<char>(SubMwErase));
    req.append(static_cast<char>(addrBits));
    req.append(static_cast<char>(0x00)); // reserved [3]
    appendU16Le(req, addr);
    appendU16Le(req, timeoutMs);
    return req;
}

QByteArray ProgrammerProtocol::buildMwCrc32Req(uint8_t addrBits, bool org16Bit, uint16_t startAddr,
                                               uint16_t count)
{
    QByteArray req;
    req.reserve(8);
    req.append(static_cast<char>(kVendorCmdProg));
    req.append(static_cast<char>(SubMwCrc32));
    req.append(static_cast<char>(addrBits));
    req.append(static_cast<char>(org16Bit ? 1 : 0));
    appendU16Le(req, startAddr);
    appendU16Le(req, count);
    return req;
}

QByteArray ProgrammerProtocol::buildIsdXferReq(uint8_t flags, const QByteArray &txData)
{
    const uint16_t len = static_cast<uint16_t>(txData.size());
    QByteArray req;
    req.reserve(5 + txData.size());
    req.append(static_cast<char>(kVendorCmdProg));
    req.append(static_cast<char>(SubIsdXfer));
    req.append(static_cast<char>(flags));
    appendU16Le(req, len);
    req.append(txData);
    return req;
}

QByteArray ProgrammerProtocol::buildIsdReadStreamReq(uint8_t opcode, uint8_t addrBytes,
                                                     uint8_t flags, uint16_t addrDelayUs,
                                                     uint16_t timeoutMs, uint32_t addr,
                                                     uint32_t totalLen)
{
    return buildIsdStreamReq(SubIsdReadStream, opcode, addrBytes, flags, addrDelayUs, timeoutMs,
                             addr, totalLen);
}

QByteArray ProgrammerProtocol::buildIsdWriteStreamReq(uint8_t opcode, uint8_t addrBytes,
                                                      uint8_t flags, uint16_t byteDelayUs,
                                                      uint16_t timeoutMs, uint32_t addr,
                                                      uint32_t totalLen)
{
    return buildIsdStreamReq(SubIsdWriteStream, opcode, addrBytes, flags, byteDelayUs, timeoutMs,
                             addr, totalLen);
}

QByteArray ProgrammerProtocol::buildIsdCrc32Req(uint8_t opcode, uint8_t addrBytes, uint8_t flags,
                                                uint16_t addrDelayUs, uint16_t timeoutMs,
                                                uint32_t addr, uint32_t totalLen)
{
    return buildIsdStreamReq(SubIsdCrc32, opcode, addrBytes, flags, addrDelayUs, timeoutMs, addr,
                             totalLen);
}

QByteArray ProgrammerProtocol::buildIsdWaitStatusReq(uint8_t pollCmd, uint8_t mask, uint8_t expect,
                                                     uint32_t timeoutMs)
{
    QByteArray req;
    req.reserve(9);
    req.append(static_cast<char>(kVendorCmdProg));
    req.append(static_cast<char>(SubIsdWaitStatus));
    req.append(static_cast<char>(pollCmd));
    req.append(static_cast<char>(mask));
    req.append(static_cast<char>(expect));
    appendU32Le(req, timeoutMs);
    return req;
}

bool ProgrammerProtocol::sendAbort(UsbBulkTransport &transport)
{
    const QByteArray req(1, static_cast<char>(kCmdTransferAbort));
    return transport.bulkWrite(req, 300, nullptr, nullptr);
}

bool ProgrammerProtocol::setPin(UsbBulkTransport &transport, uint8_t pinMask, uint8_t pinVal,
                                QString *errorOut)
{
    QByteArray resp;
    if (!transport.transferPacket(buildSetPinReq(pinMask, pinVal), resp, 1500, errorOut))
    {
        return false;
    }
    return checkProgReplyHeader(resp, SubSetPin, 3, errorOut);
}

bool ProgrammerProtocol::spiXfer(UsbBulkTransport &transport, bool keepCs, const QByteArray &txData,
                                 uint16_t rxLen, QByteArray &rxOut, QString *errorOut)
{
    QByteArray resp;
    const uint8_t flags = keepCs ? 0x01U : 0x00U;
    if (!transport.transferPacket(buildSpiXferReq(flags, txData, rxLen), resp, 2000, errorOut))
    {
        return false;
    }
    if (!checkProgReplyHeader(resp, SubSpiXfer, 5, errorOut))
    {
        return false;
    }
    const uint16_t actualLen = readU16Le(resp, 3);
    if (resp.size() < 5 + actualLen)
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("Truncated SPI_XFER payload");
        }
        return false;
    }
    rxOut = resp.mid(5, actualLen);
    return true;
}

bool ProgrammerProtocol::spiRecoverAndWake(UsbBulkTransport &transport, QString *errorOut)
{
    QByteArray rx;
    // Exit continuous read / Winbond & GigaDevice QPI mode (4 bytes of 0xFF)
    if (!spiXfer(transport, false, QByteArray(4, static_cast<char>(0xFF)), 0, rx, errorOut))
    {
        return false;
    }
    // Exit Macronix/GigaDevice QPI mode (0xF5) and Release from Deep Power-Down (0xAB)
    (void)spiXfer(transport, false, QByteArray(1, static_cast<char>(0xF5)), 0, rx, nullptr);
    (void)spiXfer(transport, false, QByteArray(1, static_cast<char>(0xAB)), 0, rx, nullptr);
    QThread::msleep(1);

    // Software Reset sequence: Enable Reset (0x66) + Reset Device (0x99), wait tRST
    if (!spiXfer(transport, false, QByteArray(1, static_cast<char>(0x66)), 0, rx, errorOut))
    {
        return false;
    }
    if (!spiXfer(transport, false, QByteArray(1, static_cast<char>(0x99)), 0, rx, errorOut))
    {
        return false;
    }
    QThread::msleep(15);
    return true;
}

bool ProgrammerProtocol::spiReadJedecId(UsbBulkTransport &transport, uint32_t &jedecIdOut,
                                        QString *errorOut)
{
    QByteArray rx;
    if (!spiXfer(transport, false, QByteArray(1, static_cast<char>(0x9F)), 3, rx, errorOut))
    {
        return false;
    }
    if (rx.size() < 3)
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("Short JEDEC ID response");
        }
        return false;
    }
    jedecIdOut = (static_cast<uint32_t>(static_cast<uint8_t>(rx[0])) << 16) |
                 (static_cast<uint32_t>(static_cast<uint8_t>(rx[1])) << 8) |
                 static_cast<uint32_t>(static_cast<uint8_t>(rx[2]));
    return true;
}

bool ProgrammerProtocol::spiReadRems(UsbBulkTransport &transport, uint16_t &remsOut,
                                     QString *errorOut)
{
    QByteArray tx(4, '\0');
    tx[0] = static_cast<char>(0x90U);
    QByteArray rx;
    if (!spiXfer(transport, false, tx, 2, rx, errorOut))
    {
        return false;
    }
    if (rx.size() < 2)
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("Short REMS response");
        }
        return false;
    }
    remsOut = (static_cast<uint16_t>(static_cast<uint8_t>(rx[0])) << 8) |
              static_cast<uint16_t>(static_cast<uint8_t>(rx[1]));
    return true;
}

bool ProgrammerProtocol::spiReadStatusReg(UsbBulkTransport &transport, uint8_t cmd, uint8_t &srOut,
                                          QString *errorOut)
{
    QByteArray rx;
    if (!spiXfer(transport, false, QByteArray(1, static_cast<char>(cmd)), 1, rx, errorOut))
    {
        return false;
    }
    if (rx.isEmpty())
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("Short status register response");
        }
        return false;
    }
    srOut = static_cast<uint8_t>(rx[0]);
    return true;
}

bool ProgrammerProtocol::spiHasQeInSr1Bit6(uint8_t manufacturerId, uint8_t sfdpQer)
{
    if (sfdpQer == 0x02U)
    {
        return true;
    }
    if (sfdpQer == 0xFFU)
    {
        // Without SFDP, fall back to vendor convention: Macronix (0xC2) and ISSI (0x9D) use SR1.bit6
        return (manufacturerId == 0xC2U || manufacturerId == 0x9DU);
    }
    return false;
}

uint8_t ProgrammerProtocol::spiSr1ProtectMask(uint8_t manufacturerId, uint8_t sfdpQer)
{
    // Preserve SR1.bit6 (0x40) when QE resides there (e.g. GD25Q256C, Macronix, ISSI)
    return spiHasQeInSr1Bit6(manufacturerId, sfdpQer) ? 0xBCU : 0xFCU;
}

bool ProgrammerProtocol::isSpiStatusProtected(uint8_t manufacturerId, uint8_t sr1,
                                              uint8_t sr2, bool sr2Valid, uint8_t sfdpQer)
{
    if ((sr1 & spiSr1ProtectMask(manufacturerId, sfdpQer)) != 0U)
    {
        return true;
    }
    if (sr2Valid && sr2 != 0xFFU && !spiHasQeInSr1Bit6(manufacturerId, sfdpQer) &&
        (sr2 & 0x40U) != 0U)
    {
        // SR2.bit6 (CMP=1) inverts BP protection on Winbond/GigaDevice parts
        return true;
    }
    return false;
}

void ProgrammerProtocol::spiDecodeStatusInfo(uint32_t jedecId, uint8_t sfdpQer,
                                               uint8_t sr1, bool sr1Valid,
                                               uint8_t sr2, bool sr2Valid,
                                               uint8_t sr3, bool sr3Valid,
                                               SpiStatusRegInfo &out)
{
    out = SpiStatusRegInfo {};
    out.jedecId = jedecId;
    out.sfdpQer = sfdpQer;
    out.sr1 = sr1;
    out.sr2 = sr2;
    out.sr3 = sr3;
    out.sr1Valid = sr1Valid;
    const bool sr2Usable = sr2Valid && (sr2 != 0xFFU);
    out.sr2Valid = sr2Usable;
    out.sr3Valid = sr3Valid && (sr3 != 0xFFU);

    const uint8_t mfgId = static_cast<uint8_t>((jedecId >> 16) & 0xFFU);
    out.qeInSr1Bit6 = spiHasQeInSr1Bit6(mfgId, sfdpQer);

    if (sfdpQer == 0x00U || sfdpQer == 0x03U)
    {
        out.qeSupported = false;
    }
    else if (out.qeInSr1Bit6)
    {
        out.qeSupported = sr1Valid;
    }
    else
    {
        out.qeSupported = sr2Usable;
    }

    if (out.qeSupported)
    {
        out.qeEnabled = out.qeInSr1Bit6 ? ((sr1 & 0x40U) != 0U) : ((sr2 & 0x02U) != 0U);
    }
    out.isProtected = sr1Valid && isSpiStatusProtected(mfgId, sr1, sr2, sr2Usable, sfdpQer);
}

namespace
{
bool spiWaitWipReady(UsbBulkTransport &transport, int timeoutMs,
                     uint8_t *sr1Out = nullptr, QString *errorOut = nullptr)
{
    QElapsedTimer timer;
    timer.start();
    uint8_t sr1 = 0U;
    while (true)
    {
        if (!ProgrammerProtocol::spiReadStatusReg(transport, 0x05U, sr1, errorOut))
        {
            return false;
        }
        if ((sr1 & 0x01U) == 0U)
        {
            if (sr1Out)
            {
                *sr1Out = sr1;
            }
            return true;
        }
        if (timer.elapsed() >= timeoutMs)
        {
            if (sr1Out)
            {
                *sr1Out = sr1;
            }
            if (errorOut)
            {
                *errorOut = QStringLiteral("SPI Flash busy (WIP=1) timed out (SR1=0x%1)")
                                .arg(sr1, 2, 16, QLatin1Char('0'))
                                .toUpper();
            }
            return false;
        }
        QThread::msleep(1);
    }
}

bool sendSpiRegWrite1(UsbBulkTransport &transport, uint8_t enableCmd, uint8_t writeCmd,
                      uint8_t val, bool volatileOnly, QString *errorOut)
{
    QByteArray rx;
    if (!ProgrammerProtocol::spiXfer(transport, false, QByteArray(1, static_cast<char>(enableCmd)),
                                     0, rx, errorOut))
    {
        return false;
    }
    QByteArray tx(2, '\0');
    tx[0] = static_cast<char>(writeCmd);
    tx[1] = static_cast<char>(val);
    if (!ProgrammerProtocol::spiXfer(transport, false, tx, 0, rx, errorOut))
    {
        return false;
    }
    if (volatileOnly)
    {
        QThread::msleep(2);
        return true;
    }
    return spiWaitWipReady(transport, 1000, nullptr, errorOut);
}

bool sendSpiRegWrite2(UsbBulkTransport &transport, uint8_t enableCmd, uint8_t v1, uint8_t v2,
                      bool volatileOnly, QString *errorOut)
{
    QByteArray rx;
    if (!ProgrammerProtocol::spiXfer(transport, false, QByteArray(1, static_cast<char>(enableCmd)),
                                     0, rx, errorOut))
    {
        return false;
    }
    QByteArray tx(3, '\0');
    tx[0] = static_cast<char>(0x01U);
    tx[1] = static_cast<char>(v1);
    tx[2] = static_cast<char>(v2);
    if (!ProgrammerProtocol::spiXfer(transport, false, tx, 0, rx, errorOut))
    {
        return false;
    }
    if (volatileOnly)
    {
        QThread::msleep(2);
        return true;
    }
    return spiWaitWipReady(transport, 1000, nullptr, errorOut);
}

bool preferTwoByteStatusWrite(bool sr2Supported, uint8_t sfdpQer, uint8_t sr2Ref, bool forceWhenUnknown)
{
    if (!sr2Supported)
    {
        return false;
    }
    if (sfdpQer == 0x01U || sfdpQer == 0x04U || sfdpQer == 0x05U)
    {
        return true;
    }
    return (sfdpQer == 0xFFU) && (forceWhenUnknown || sr2Ref != 0U);
}

bool restoreSr2Value(UsbBulkTransport &transport, uint8_t curSr1Masked, uint8_t expectedSr2)
{
    uint8_t cur = 0U;
    if (sendSpiRegWrite1(transport, 0x06U, 0x31U, expectedSr2, false, nullptr) &&
        ProgrammerProtocol::spiReadStatusReg(transport, 0x35U, cur, nullptr) &&
        (cur & 0x02U) == (expectedSr2 & 0x02U))
    {
        return true;
    }
    if (sendSpiRegWrite2(transport, 0x06U, curSr1Masked, expectedSr2, false, nullptr) &&
        ProgrammerProtocol::spiReadStatusReg(transport, 0x35U, cur, nullptr) &&
        (cur & 0x02U) == (expectedSr2 & 0x02U))
    {
        return true;
    }
    if (sendSpiRegWrite1(transport, 0x50U, 0x31U, expectedSr2, true, nullptr) &&
        ProgrammerProtocol::spiReadStatusReg(transport, 0x35U, cur, nullptr) &&
        (cur & 0x02U) == (expectedSr2 & 0x02U))
    {
        return true;
    }
    return sendSpiRegWrite2(transport, 0x50U, curSr1Masked, expectedSr2, true, nullptr);
}
} // namespace

bool ProgrammerProtocol::spiReadStatusAll(UsbBulkTransport &transport, SpiStatusRegInfo &infoOut,
                                          QString *errorOut)
{
    infoOut = SpiStatusRegInfo {};

    uint32_t jedecId = 0U;
    (void)spiReadJedecId(transport, jedecId, nullptr);

    SfdpInfo sfdp;
    const uint8_t sfdpQer = spiReadSfdp(transport, sfdp, nullptr) && sfdp.valid ? sfdp.qer : 0xFFU;

    uint8_t sr1 = 0U;
    if (!spiWaitWipReady(transport, 1000, &sr1, errorOut))
    {
        return false;
    }

    uint8_t sr2 = 0U;
    uint8_t sr3 = 0U;
    const bool sr2Ok = spiReadStatusReg(transport, 0x35U, sr2, nullptr);
    const bool sr3Ok = spiReadStatusReg(transport, 0x15U, sr3, nullptr);
    spiDecodeStatusInfo(jedecId, sfdpQer, sr1, true, sr2, sr2Ok, sr3, sr3Ok, infoOut);
    return true;
}

bool ProgrammerProtocol::spiWriteStatusRegs(UsbBulkTransport &transport,
                                              uint8_t manufacturerId,
                                              uint8_t sfdpQer,
                                              bool writeSr1, uint8_t targetSr1,
                                              bool writeSr2, uint8_t targetSr2,
                                              bool writeSr3, uint8_t targetSr3,
                                              bool volatileOnly,
                                              SpiStatusRegInfo *readbackOut,
                                              QString *errorOut)
{
    uint8_t curSr1 = 0U;
    if (!spiWaitWipReady(transport, 1000, &curSr1, errorOut))
    {
        return false;
    }

    uint8_t curSr2 = 0U;
    const bool curSr2Ok = spiReadStatusReg(transport, 0x35U, curSr2, nullptr);
    uint8_t curSr3 = 0U;
    (void)spiReadStatusReg(transport, 0x15U, curSr3, nullptr);

    if (sfdpQer == 0xFFU)
    {
        SfdpInfo sfdp;
        if (spiReadSfdp(transport, sfdp, nullptr) && sfdp.valid)
        {
            sfdpQer = sfdp.qer;
        }
    }

    const bool qeInSr1 = spiHasQeInSr1Bit6(manufacturerId, sfdpQer);
    const bool sr2Supported = curSr2Ok && (curSr2 != 0xFFU) && !qeInSr1;
    const uint8_t effSr1 = static_cast<uint8_t>(targetSr1 & 0xFCU);
    const uint8_t curSr1Masked = static_cast<uint8_t>(curSr1 & 0xFCU);
    const uint8_t enableCmd = volatileOnly ? 0x50U : 0x06U;
    const bool use2Byte01 = preferTwoByteStatusWrite(sr2Supported, sfdpQer, curSr2, writeSr2);

    if (writeSr1 && writeSr2)
    {
        if (use2Byte01)
        {
            if (!sendSpiRegWrite2(transport, enableCmd, effSr1, targetSr2, volatileOnly, errorOut))
            {
                return false;
            }
            uint8_t sr1Now = 0U;
            uint8_t sr2Now = 0U;
            const bool r1 = spiReadStatusReg(transport, 0x05U, sr1Now, nullptr);
            const bool r2 = spiReadStatusReg(transport, 0x35U, sr2Now, nullptr);
            if (!r1 || ((sr1Now & 0xFCU) != effSr1) || !r2 ||
                ((sr2Now & 0x7FU) != (targetSr2 & 0x7FU)))
            {
                if (!sendSpiRegWrite1(transport, enableCmd, 0x01U, effSr1, volatileOnly, errorOut) ||
                    !sendSpiRegWrite1(transport, enableCmd, 0x31U, targetSr2, volatileOnly, errorOut))
                {
                    return false;
                }
            }
        }
        else
        {
            if (!sendSpiRegWrite1(transport, enableCmd, 0x01U, effSr1, volatileOnly, errorOut))
            {
                return false;
            }
            if (sr2Supported)
            {
                if (!sendSpiRegWrite1(transport, enableCmd, 0x31U, targetSr2, volatileOnly, errorOut))
                {
                    return false;
                }
                uint8_t sr2Now = 0U;
                if (spiReadStatusReg(transport, 0x35U, sr2Now, nullptr) &&
                    ((sr2Now & 0x7FU) != (targetSr2 & 0x7FU)))
                {
                    if (!sendSpiRegWrite2(transport, enableCmd, effSr1, targetSr2, volatileOnly, errorOut))
                    {
                        return false;
                    }
                }
            }
        }
    }
    else if (writeSr1)
    {
        if (use2Byte01)
        {
            if (!sendSpiRegWrite2(transport, enableCmd, effSr1, curSr2, volatileOnly, errorOut))
            {
                return false;
            }
            uint8_t sr1Now = 0U;
            if (!spiReadStatusReg(transport, 0x05U, sr1Now, nullptr) ||
                ((sr1Now & 0xFCU) != effSr1))
            {
                if (!sendSpiRegWrite1(transport, enableCmd, 0x01U, effSr1, volatileOnly, errorOut))
                {
                    return false;
                }
            }
        }
        else if (!sendSpiRegWrite1(transport, enableCmd, 0x01U, effSr1, volatileOnly, errorOut))
        {
            return false;
        }

        // Guard against 1-byte 0x01 clearing SR2.bit1 (QE) on legacy GD25Q parts
        if (sr2Supported)
        {
            uint8_t sr2Now = 0U;
            if (spiReadStatusReg(transport, 0x35U, sr2Now, nullptr) &&
                ((sr2Now & 0x02U) != (curSr2 & 0x02U)))
            {
                (void)restoreSr2Value(transport, effSr1, curSr2);
            }
        }
    }
    else if (writeSr2)
    {
        const bool try2ByteFirst =
            (sfdpQer == 0x01U || sfdpQer == 0x04U || sfdpQer == 0x05U);
        if (try2ByteFirst)
        {
            if (!sendSpiRegWrite2(transport, enableCmd, curSr1Masked, targetSr2, volatileOnly, errorOut))
            {
                return false;
            }
            uint8_t sr2Now = 0U;
            if (!spiReadStatusReg(transport, 0x35U, sr2Now, nullptr) ||
                ((sr2Now & 0x7FU) != (targetSr2 & 0x7FU)))
            {
                if (!sendSpiRegWrite1(transport, enableCmd, 0x31U, targetSr2, volatileOnly, errorOut))
                {
                    return false;
                }
            }
        }
        else
        {
            if (!sendSpiRegWrite1(transport, enableCmd, 0x31U, targetSr2, volatileOnly, errorOut))
            {
                return false;
            }
            uint8_t sr2Now = 0U;
            if (!spiReadStatusReg(transport, 0x35U, sr2Now, nullptr) ||
                ((sr2Now & 0x7FU) != (targetSr2 & 0x7FU)))
            {
                if (!sendSpiRegWrite2(transport, enableCmd, curSr1Masked, targetSr2, volatileOnly, errorOut))
                {
                    return false;
                }
            }
        }
    }

    if (writeSr3)
    {
        if (!sendSpiRegWrite1(transport, enableCmd, 0x11U, targetSr3, volatileOnly, errorOut))
        {
            return false;
        }
    }

    SpiStatusRegInfo rb;
    if (!spiReadStatusAll(transport, rb, errorOut))
    {
        return false;
    }
    if (readbackOut)
    {
        *readbackOut = rb;
    }

    QStringList mismatches;
    if (writeSr1 && ((rb.sr1 & 0xFCU) != effSr1))
    {
        mismatches.push_back(QStringLiteral("SR1 wrote 0x%1, read back 0x%2")
                                 .arg(effSr1, 2, 16, QLatin1Char('0'))
                                 .arg(rb.sr1, 2, 16, QLatin1Char('0'))
                                 .toUpper());
    }
    if (writeSr2 && rb.sr2Valid && ((rb.sr2 & 0x7FU) != (targetSr2 & 0x7FU)))
    {
        mismatches.push_back(QStringLiteral("SR2 wrote 0x%1, read back 0x%2")
                                 .arg(targetSr2, 2, 16, QLatin1Char('0'))
                                 .arg(rb.sr2, 2, 16, QLatin1Char('0'))
                                 .toUpper());
    }
    if (writeSr3 && rb.sr3Valid && (rb.sr3 != targetSr3))
    {
        mismatches.push_back(QStringLiteral("SR3 wrote 0x%1, read back 0x%2")
                                 .arg(targetSr3, 2, 16, QLatin1Char('0'))
                                 .arg(rb.sr3, 2, 16, QLatin1Char('0'))
                                 .toUpper());
    }

    if (!mismatches.isEmpty())
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral(
                            "Status register write did not stick (%1). "
                            "Check WP# pin, SRP0/SRP1 protection, or OTP lock bits.")
                            .arg(mismatches.join(QStringLiteral("; ")));
        }
        return false;
    }
    return true;
}

bool ProgrammerProtocol::spiUnlockProtection(UsbBulkTransport &transport,
                                             uint8_t manufacturerId,
                                             bool *wasProtectedOut,
                                             uint8_t *sr1BeforeOut,
                                             uint8_t *sr2BeforeOut,
                                             uint8_t sfdpQer,
                                             QString *errorOut)
{
    if (wasProtectedOut)
    {
        *wasProtectedOut = false;
    }
    if (sr1BeforeOut)
    {
        *sr1BeforeOut = 0U;
    }
    if (sr2BeforeOut)
    {
        *sr2BeforeOut = 0U;
    }

    uint8_t sr1 = 0U;
    if (!spiWaitWipReady(transport, 1000, &sr1, errorOut))
    {
        return false;
    }

    uint8_t sr2 = 0U;
    uint8_t sr3 = 0U;
    const bool sr2Ok = spiReadStatusReg(transport, 0x35U, sr2, nullptr);
    const bool sr3Ok = spiReadStatusReg(transport, 0x15U, sr3, nullptr);
    if (sr1BeforeOut)
    {
        *sr1BeforeOut = sr1;
    }
    if (sr2BeforeOut)
    {
        *sr2BeforeOut = sr2Ok ? sr2 : 0U;
    }

    // Only pay the SFDP lookup cost when protection bits might be set (e.g. GD25Q256C SR1.bit6=QE)
    if (sfdpQer == 0xFFU && (sr1 & 0xFCU) != 0U)
    {
        SfdpInfo sfdp;
        if (spiReadSfdp(transport, sfdp, nullptr) && sfdp.valid)
        {
            sfdpQer = sfdp.qer;
        }
    }

    const uint8_t protectMask = spiSr1ProtectMask(manufacturerId, sfdpQer);
    const bool qeInSr1 = spiHasQeInSr1Bit6(manufacturerId, sfdpQer);
    const bool sr2Supported = sr2Ok && (sr2 != 0xFFU) && !qeInSr1;
    const bool needCmpClear = sr2Supported && ((sr2 & 0x40U) != 0U);
    const bool needSr1Clear = (sr1 & protectMask) != 0U;
    const bool wpsActive = sr3Ok && (sr3 != 0xFFU) && ((sr3 & 0x04U) != 0U);

    if (wasProtectedOut)
    {
        *wasProtectedOut = needSr1Clear || needCmpClear || wpsActive;
    }

    QByteArray rx;
    auto sendSimpleCmd = [&](uint8_t opcode) -> bool {
        return spiXfer(transport, false, QByteArray(1, static_cast<char>(opcode)), 0, rx, errorOut);
    };

    const uint8_t targetSr1 = static_cast<uint8_t>(sr1 & ~protectMask & 0xFCU);
    const uint8_t targetSr2 = needCmpClear ? static_cast<uint8_t>(sr2 & ~0x40U) : sr2;
    const bool use2Byte01 = preferTwoByteStatusWrite(sr2Supported, sfdpQer, targetSr2, needCmpClear);

    auto tryClearProtection = [&](uint8_t enableCmd, bool volatileOnly) -> bool {
        if (needSr1Clear && needCmpClear)
        {
            if (use2Byte01)
            {
                if (!sendSpiRegWrite2(transport, enableCmd, targetSr1, targetSr2, volatileOnly,
                                      errorOut))
                {
                    return false;
                }
                uint8_t sr1Cur = 0U;
                uint8_t sr2Cur = 0U;
                const bool r1 = spiReadStatusReg(transport, 0x05U, sr1Cur, nullptr);
                const bool r2 = spiReadStatusReg(transport, 0x35U, sr2Cur, nullptr);
                if (!r1 || !r2 || isSpiStatusProtected(manufacturerId, sr1Cur, sr2Cur, true, sfdpQer))
                {
                    if (!sendSpiRegWrite1(transport, enableCmd, 0x01U, targetSr1, volatileOnly,
                                          errorOut) ||
                        !sendSpiRegWrite1(transport, enableCmd, 0x31U, targetSr2, volatileOnly,
                                          errorOut))
                    {
                        return false;
                    }
                }
            }
            else
            {
                if (!sendSpiRegWrite1(transport, enableCmd, 0x01U, targetSr1, volatileOnly, errorOut) ||
                    !sendSpiRegWrite1(transport, enableCmd, 0x31U, targetSr2, volatileOnly, errorOut))
                {
                    return false;
                }
                uint8_t sr1Cur = 0U;
                uint8_t sr2Cur = 0U;
                const bool r1 = spiReadStatusReg(transport, 0x05U, sr1Cur, nullptr);
                const bool r2 = spiReadStatusReg(transport, 0x35U, sr2Cur, nullptr);
                if (!r1 || !r2 || isSpiStatusProtected(manufacturerId, sr1Cur, sr2Cur, true, sfdpQer))
                {
                    if (!sendSpiRegWrite2(transport, enableCmd, targetSr1, targetSr2, volatileOnly,
                                          errorOut))
                    {
                        return false;
                    }
                }
            }
        }
        else if (needSr1Clear)
        {
            if (use2Byte01)
            {
                if (!sendSpiRegWrite2(transport, enableCmd, targetSr1, targetSr2, volatileOnly,
                                      errorOut))
                {
                    return false;
                }
                uint8_t sr1Cur = 0U;
                if (!spiReadStatusReg(transport, 0x05U, sr1Cur, nullptr) ||
                    ((sr1Cur & protectMask) != 0U))
                {
                    if (!sendSpiRegWrite1(transport, enableCmd, 0x01U, targetSr1, volatileOnly,
                                          errorOut))
                    {
                        return false;
                    }
                }
            }
            else if (!sendSpiRegWrite1(transport, enableCmd, 0x01U, targetSr1, volatileOnly, errorOut))
            {
                return false;
            }
        }
        else if (needCmpClear)
        {
            if (sfdpQer == 0x01U || sfdpQer == 0x04U || sfdpQer == 0x05U)
            {
                if (!sendSpiRegWrite2(transport, enableCmd, targetSr1, targetSr2, volatileOnly,
                                      errorOut))
                {
                    return false;
                }
                uint8_t sr2Cur = 0U;
                if (!spiReadStatusReg(transport, 0x35U, sr2Cur, nullptr) || ((sr2Cur & 0x40U) != 0U))
                {
                    if (!sendSpiRegWrite1(transport, enableCmd, 0x31U, targetSr2, volatileOnly,
                                          errorOut))
                    {
                        return false;
                    }
                }
            }
            else
            {
                if (!sendSpiRegWrite1(transport, enableCmd, 0x31U, targetSr2, volatileOnly, errorOut))
                {
                    return false;
                }
                uint8_t sr2Cur = 0U;
                if (!spiReadStatusReg(transport, 0x35U, sr2Cur, nullptr) || ((sr2Cur & 0x40U) != 0U))
                {
                    if (!sendSpiRegWrite2(transport, enableCmd, targetSr1, targetSr2, volatileOnly,
                                          errorOut))
                    {
                        return false;
                    }
                }
            }
        }
        return true;
    };

    if (needSr1Clear || needCmpClear)
    {
        if (!tryClearProtection(0x06U, false))
        {
            return false;
        }
        uint8_t sr1Cur = 0U;
        uint8_t sr2Cur = 0U;
        (void)spiReadStatusReg(transport, 0x05U, sr1Cur, nullptr);
        const bool sr2CurOk = sr2Supported && spiReadStatusReg(transport, 0x35U, sr2Cur, nullptr);
        if (isSpiStatusProtected(manufacturerId, sr1Cur, sr2Cur, sr2CurOk, sfdpQer))
        {
            if (!tryClearProtection(0x50U, true))
            {
                return false;
            }
        }

        // Preserve SR2.bit1 (QE) if clearing SR1 accidentally cleared SR2 on legacy parts
        if (sr2Supported)
        {
            uint8_t sr2After = 0U;
            if (spiReadStatusReg(transport, 0x35U, sr2After, nullptr) &&
                ((sr2After & 0x02U) != (targetSr2 & 0x02U)))
            {
                (void)restoreSr2Value(transport, targetSr1, targetSr2);
            }
        }
    }

    // Also issue Global Block/Sector Unlock (0x98) for WPS=1 / individual-block-lock flashes
    if (sendSimpleCmd(0x06U))
    {
        (void)sendSimpleCmd(0x98U);
        (void)spiWaitWipReady(transport, 200, nullptr, nullptr);
        (void)sendSimpleCmd(0x04U);
    }

    uint8_t sr1Final = 0U;
    if (!spiReadStatusReg(transport, 0x05U, sr1Final, errorOut))
    {
        return false;
    }
    uint8_t sr2Final = 0U;
    const bool sr2FinalOk =
        sr2Supported && spiReadStatusReg(transport, 0x35U, sr2Final, nullptr);
    if (isSpiStatusProtected(manufacturerId, sr1Final, sr2Final, sr2FinalOk, sfdpQer))
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral(
                            "SPI Flash is write-protected and cannot be unlocked "
                            "(SR1=0x%1, SR2=0x%2). Check WP# pin (Pin 9 on SOP16) or OTP lock.")
                            .arg(sr1Final, 2, 16, QLatin1Char('0'))
                            .arg(sr2FinalOk ? sr2Final : sr2, 2, 16, QLatin1Char('0'))
                            .toUpper();
        }
        return false;
    }

    if (!sendSimpleCmd(0x06U))
    {
        return false;
    }
    uint8_t srWel = 0U;
    if (!spiReadStatusReg(transport, 0x05U, srWel, errorOut))
    {
        return false;
    }
    (void)sendSimpleCmd(0x04U);
    if ((srWel & 0x02U) == 0U)
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral(
                            "SPI Write Enable (0x06) did not set WEL (SR1=0x%1). "
                            "Check SPI wiring, CS#, or hardware write protection.")
                            .arg(srWel, 2, 16, QLatin1Char('0'))
                            .toUpper();
        }
        return false;
    }

    return true;
}

namespace
{
int findSfdpParamHeaderOffset(const QByteArray &headerBlock, uint8_t targetIdLsb,
                              uint8_t targetIdMsb)
{
    if (headerBlock.size() < 16)
    {
        return -1;
    }
    const int nphCount = qMin<int>(16, static_cast<uint8_t>(headerBlock[6]) + 1);
    int fallbackOff = -1;
    for (int i = 0; i < nphCount; ++i)
    {
        const int off = 8 + i * 8;
        if (off + 8 > headerBlock.size())
        {
            break;
        }
        const uint8_t idLsb = static_cast<uint8_t>(headerBlock[off]);
        const uint8_t idMsb = static_cast<uint8_t>(headerBlock[off + 7]);
        if (idLsb == targetIdLsb && idMsb == targetIdMsb)
        {
            return off;
        }
        if (fallbackOff < 0 && targetIdLsb == 0x00U && idLsb == 0x00U)
        {
            fallbackOff = off;
        }
    }
    return fallbackOff;
}
} // namespace

bool ProgrammerProtocol::parseSfdpTables(const QByteArray &headerAndParamHeaders,
                                         const QByteArray &bfptData,
                                         SfdpInfo &outInfo,
                                         QString *errorOut,
                                         const QByteArray &fourBaitData)
{
    outInfo = SfdpInfo{};
    auto fail = [errorOut](const QString &msg) -> bool {
        if (errorOut)
        {
            *errorOut = msg;
        }
        return false;
    };

    if (headerAndParamHeaders.size() < 16)
    {
        return fail(QStringLiteral("SFDP header too short"));
    }
    if (headerAndParamHeaders[0] != 'S' || headerAndParamHeaders[1] != 'F' ||
        headerAndParamHeaders[2] != 'D' || headerAndParamHeaders[3] != 'P')
    {
        return fail(QStringLiteral("Missing SFDP magic signature"));
    }

    outInfo.minorRev = static_cast<uint8_t>(headerAndParamHeaders[4]);
    outInfo.majorRev = static_cast<uint8_t>(headerAndParamHeaders[5]);

    const int bfptHdrOffset = findSfdpParamHeaderOffset(headerAndParamHeaders, 0x00U, 0xFFU);
    if (bfptHdrOffset < 0)
    {
        return fail(QStringLiteral("JESD216 Basic Flash Parameter Table header not found"));
    }

    if (bfptData.size() < 36)
    {
        return fail(QStringLiteral("JESD216 BFPT payload too short"));
    }

    const uint32_t dw0 = readU32Le(bfptData, 0);
    const uint32_t dw1 = readU32Le(bfptData, 4);

    uint64_t capBytes = 0ULL;
    if ((dw1 & 0x80000000U) == 0U)
    {
        capBytes = (static_cast<uint64_t>(dw1) + 1ULL) / 8ULL;
    }
    else
    {
        const uint32_t exp = dw1 & 0x7FFFFFFFU;
        if (exp < 10U || exp > 32U)
        {
            return fail(QStringLiteral("Invalid SFDP exponential density"));
        }
        capBytes = 1ULL << (exp - 3U);
    }

    if (capBytes < 1024ULL || capBytes > 512ULL * 1024ULL * 1024ULL)
    {
        return fail(QStringLiteral("SFDP capacity out of supported range"));
    }

    outInfo.capacityBytes = static_cast<uint32_t>(capBytes);
    const uint32_t addrMode = (dw0 >> 17) & 0x03U;
    outInfo.fourByteMode = (addrMode == 0x02U) || (capBytes > 16ULL * 1024ULL * 1024ULL);
    outInfo.addrBytes = outInfo.fourByteMode ? 4U : 3U;

    uint32_t minEraseSz = 0xFFFFFFFFU;
    uint8_t minEraseOp = 0U;
    int minEraseIdx = -1;
    uint32_t blkEraseSz = 0U;
    uint8_t blkEraseOp = 0U;
    int blkEraseIdx = -1;
    uint32_t maxEraseSz = 0U;
    uint8_t maxEraseOp = 0U;
    int maxEraseIdx = -1;

    for (int idx = 0; idx < 4; ++idx)
    {
        const int off = 28 + idx * 2;
        const uint8_t sizeExp = static_cast<uint8_t>(bfptData[off]);
        const uint8_t opcode = static_cast<uint8_t>(bfptData[off + 1]);
        if (sizeExp >= 8U && sizeExp <= 24U && opcode != 0x00U && opcode != 0xFFU)
        {
            const uint32_t sz = 1U << sizeExp;
            if (sz < minEraseSz)
            {
                minEraseSz = sz;
                minEraseOp = opcode;
                minEraseIdx = idx;
            }
            if (sz <= 65536U && sz > blkEraseSz)
            {
                blkEraseSz = sz;
                blkEraseOp = opcode;
                blkEraseIdx = idx;
            }
            if (sz > maxEraseSz)
            {
                maxEraseSz = sz;
                maxEraseOp = opcode;
                maxEraseIdx = idx;
            }
        }
    }

    int chosenSectorIdx = -1;
    if (minEraseOp != 0U)
    {
        outInfo.sectorSize = minEraseSz;
        outInfo.sectorEraseOp = minEraseOp;
        chosenSectorIdx = minEraseIdx;
    }
    else if ((dw0 & 0x03U) == 0x01U)
    {
        outInfo.sectorSize = 4096U;
        outInfo.sectorEraseOp = static_cast<uint8_t>((dw0 >> 8) & 0xFFU);
    }

    int chosenBlockIdx = -1;
    if (blkEraseOp != 0U)
    {
        outInfo.blockSize = blkEraseSz;
        outInfo.blockEraseOp = blkEraseOp;
        chosenBlockIdx = blkEraseIdx;
    }
    else if (maxEraseOp != 0U)
    {
        outInfo.blockSize = maxEraseSz;
        outInfo.blockEraseOp = maxEraseOp;
        chosenBlockIdx = maxEraseIdx;
    }

    if (bfptData.size() >= 44)
    {
        const uint32_t dw10 = readU32Le(bfptData, 40);
        const uint32_t pageExp = (dw10 >> 4) & 0x0FU;
        if (pageExp >= 4U && pageExp <= 12U)
        {
            outInfo.pageSize = static_cast<uint16_t>(1U << pageExp);
        }
    }
    if (bfptData.size() >= 60)
    {
        const uint32_t dw14 = readU32Le(bfptData, 56);
        outInfo.qer = static_cast<uint8_t>((dw14 >> 20) & 0x07U);
    }

    if (fourBaitData.size() >= 8)
    {
        const uint32_t fbDw0 = readU32Le(fourBaitData, 0);
        const uint32_t fbDw1 = readU32Le(fourBaitData, 4);
        outInfo.has4Bait = true;
        outInfo.supportsNative4BRead = (fbDw0 & (1U << 0)) != 0U;
        outInfo.read4BOp = 0x13U;
        outInfo.supportsNative4BProg = (fbDw0 & (1U << 6)) != 0U;
        outInfo.prog4BOp = 0x12U;

        if (chosenSectorIdx >= 0 && chosenSectorIdx < 4 &&
            (fbDw0 & (1U << (9 + chosenSectorIdx))) != 0U)
        {
            const uint8_t op = static_cast<uint8_t>((fbDw1 >> (chosenSectorIdx * 8)) & 0xFFU);
            if (op != 0x00U && op != 0xFFU)
            {
                outInfo.supportsNative4BSectorErase = true;
                outInfo.sectorErase4BOp = op;
            }
        }
        if (chosenBlockIdx >= 0 && chosenBlockIdx < 4 &&
            (fbDw0 & (1U << (9 + chosenBlockIdx))) != 0U)
        {
            const uint8_t op = static_cast<uint8_t>((fbDw1 >> (chosenBlockIdx * 8)) & 0xFFU);
            if (op != 0x00U && op != 0xFFU)
            {
                outInfo.supportsNative4BBlockErase = true;
                outInfo.blockErase4BOp = op;
            }
        }
    }

    outInfo.valid = true;
    return true;
}

bool ProgrammerProtocol::spiReadSfdp(UsbBulkTransport &transport, SfdpInfo &outInfo, QString *errorOut)
{
    outInfo = SfdpInfo{};

    auto readSfdpRange = [&transport](uint32_t addr, uint32_t len, QByteArray &out,
                                      QString *err) -> bool {
        out.clear();
        out.reserve(static_cast<int>(len));
        uint32_t done = 0U;
        while (done < len)
        {
            const uint16_t chunk = static_cast<uint16_t>(qMin<uint32_t>(32U, len - done));
            const uint32_t curAddr = addr + done;
            QByteArray tx(5, '\0');
            tx[0] = static_cast<char>(0x5AU);
            tx[1] = static_cast<char>((curAddr >> 16) & 0xFFU);
            tx[2] = static_cast<char>((curAddr >> 8) & 0xFFU);
            tx[3] = static_cast<char>(curAddr & 0xFFU);
            tx[4] = static_cast<char>(0x00U); // 8 dummy clocks per JESD216

            QByteArray rx;
            if (!spiXfer(transport, false, tx, chunk, rx, err))
            {
                return false;
            }
            if (rx.size() < chunk)
            {
                if (err)
                {
                    *err = QStringLiteral("Short SFDP read response");
                }
                return false;
            }
            out.append(rx.constData(), chunk);
            done += chunk;
        }
        return true;
    };

    QByteArray sfdpHeader;
    if (!readSfdpRange(0x000000U, 8U, sfdpHeader, errorOut))
    {
        return false;
    }
    if (sfdpHeader.size() < 8 || sfdpHeader[0] != 'S' || sfdpHeader[1] != 'F' ||
        sfdpHeader[2] != 'D' || sfdpHeader[3] != 'P')
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("Device does not contain a valid SFDP table");
        }
        return false;
    }

    const int nphCount = qMin<int>(16, static_cast<uint8_t>(sfdpHeader[6]) + 1);
    QByteArray paramHeaders;
    if (!readSfdpRange(0x000008U, static_cast<uint32_t>(nphCount * 8), paramHeaders, errorOut))
    {
        return false;
    }

    const QByteArray headerBlock = sfdpHeader + paramHeaders;
    const int bfptOff = findSfdpParamHeaderOffset(headerBlock, 0x00U, 0xFFU);
    if (bfptOff < 0)
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("JESD216 BFPT parameter header not found");
        }
        return false;
    }

    const uint32_t bfptDwords = qBound<uint32_t>(9U, static_cast<uint8_t>(headerBlock[bfptOff + 3]), 24U);
    const uint32_t bfptPtr = static_cast<uint32_t>(static_cast<uint8_t>(headerBlock[bfptOff + 4])) |
                             (static_cast<uint32_t>(static_cast<uint8_t>(headerBlock[bfptOff + 5])) << 8) |
                             (static_cast<uint32_t>(static_cast<uint8_t>(headerBlock[bfptOff + 6])) << 16);

    QByteArray bfptData;
    if (!readSfdpRange(bfptPtr, bfptDwords * 4U, bfptData, errorOut))
    {
        return false;
    }

    QByteArray fourBaitData;
    const int fourBaitOff = findSfdpParamHeaderOffset(headerBlock, 0x84U, 0xFFU);
    if (fourBaitOff >= 0 && static_cast<uint8_t>(headerBlock[fourBaitOff + 3]) >= 2U)
    {
        const uint32_t fbPtr =
            static_cast<uint32_t>(static_cast<uint8_t>(headerBlock[fourBaitOff + 4])) |
            (static_cast<uint32_t>(static_cast<uint8_t>(headerBlock[fourBaitOff + 5])) << 8) |
            (static_cast<uint32_t>(static_cast<uint8_t>(headerBlock[fourBaitOff + 6])) << 16);
        (void)readSfdpRange(fbPtr, 8U, fourBaitData, nullptr);
    }

    return parseSfdpTables(headerBlock, bfptData, outInfo, errorOut, fourBaitData);
}

bool ProgrammerProtocol::spiEnter4ByteMode(UsbBulkTransport &transport, bool enter,
                                           QString *errorOut)
{
    const uint8_t op = enter ? 0xB7U : 0xE9U;
    QByteArray rx;
    return spiXfer(transport, false, QByteArray(1, static_cast<char>(op)), 0, rx, errorOut);
}

bool ProgrammerProtocol::spiReadStream(UsbBulkTransport &transport, uint8_t readOp,
                                       uint8_t addrBytes, uint8_t dummyBytes, uint32_t addr,
                                       uint32_t totalLen, QByteArray &dataOut,
                                       uint32_t *deviceCrcOut, const ProgressCb &progress,
                                       const std::atomic_bool *abortFlag, QString *errorOut)
{
    if (totalLen == 0U)
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("totalLen must be > 0");
        }
        return false;
    }

    const QByteArray req = buildSpiReadStreamReq(readOp, addrBytes, dummyBytes, addr, totalLen);
    if (!transport.bulkWrite(req, 2000, nullptr, errorOut))
    {
        return false;
    }

    const uint16_t mps = qMax<uint16_t>(64U, transport.maxPacketSize());
    QByteArray readyPkt;
    if (!transport.bulkRead(readyPkt, qMax<int>(mps, 512), 4000, errorOut))
    {
        return false;
    }

    if (readyPkt.size() == 11 &&
        static_cast<uint8_t>(readyPkt[0]) == kVendorCmdProg &&
        static_cast<uint8_t>(readyPkt[1]) == SubSpiReadStream &&
        static_cast<uint8_t>(readyPkt[2]) != Ok)
    {
        checkProgReplyHeader(readyPkt, SubSpiReadStream, 11, errorOut);
        return false;
    }

    if (!checkProgReplyHeader(readyPkt, SubSpiReadStream, 5, errorOut))
    {
        return false;
    }
    const uint16_t chunkSize = qMax<uint16_t>(mps, readU16Le(readyPkt, 3));
    if (readyPkt.size() == mps)
    {
        QByteArray zlp;
        (void)transport.bulkRead(zlp, mps, 100, nullptr);
    }

    dataOut.clear();
    dataOut.reserve(static_cast<qsizetype>(totalLen));
    const uint32_t readBlockCap = qMax<uint32_t>(chunkSize, 2048U);

    while (static_cast<uint32_t>(dataOut.size()) < totalLen)
    {
        if (isAborted(abortFlag))
        {
            if (errorOut)
            {
                *errorOut = QStringLiteral("SPI read cancelled by user");
            }
            return false;
        }
        const uint32_t remaining = totalLen - static_cast<uint32_t>(dataOut.size());
        const uint32_t want = qMin(remaining, readBlockCap);
        // Submit at least mps to avoid USB overflow while reading full blocks cleanly
        const int askLen = static_cast<int>(((want + mps - 1U) / mps) * mps);
        QByteArray chunk;
        if (!transport.bulkRead(chunk, askLen, 6000, errorOut))
        {
            return false;
        }
        if (chunk.isEmpty())
        {
            continue;
        }
        const int take = qMin(chunk.size(), static_cast<int>(remaining));
        dataOut.append(chunk.constData(), take);
        if (progress)
        {
            progress(static_cast<uint32_t>(dataOut.size()), totalLen);
        }
    }

    // Consume trailing ZLP if totalLen is an exact multiple of mps
    QByteArray endPkt;
    for (int attempt = 0; attempt < 2; ++attempt)
    {
        if (!transport.bulkRead(endPkt, qMax<int>(mps, 512), 4000, errorOut))
        {
            return false;
        }
        if (!endPkt.isEmpty())
        {
            break;
        }
    }
    if (!checkProgReplyHeader(endPkt, SubSpiReadStream, 11, errorOut))
    {
        return false;
    }
    const uint32_t bytesDone = readU32Le(endPkt, 3);
    const uint32_t devCrc = readU32Le(endPkt, 7);
    if (deviceCrcOut)
    {
        *deviceCrcOut = devCrc;
    }
    if (bytesDone != totalLen)
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("SPI read byte count mismatch (%1 vs %2)")
                            .arg(bytesDone)
                            .arg(totalLen);
        }
        return false;
    }
    const uint32_t hostCrc =
        calcIeeeCrc32(reinterpret_cast<const uint8_t *>(dataOut.constData()),
                      static_cast<size_t>(dataOut.size()));
    if (hostCrc != devCrc)
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("SPI USB stream CRC32 mismatch (host 0x%1 vs dev 0x%2)")
                            .arg(hostCrc, 8, 16, QLatin1Char('0'))
                            .arg(devCrc, 8, 16, QLatin1Char('0'));
        }
        return false;
    }
    return true;
}

bool ProgrammerProtocol::spiWriteStream(UsbBulkTransport &transport, uint8_t progOp,
                                        uint8_t addrBytes, uint16_t pageSize,
                                        uint16_t wipTimeoutMs, uint32_t addr,
                                        const QByteArray &data, uint32_t *deviceCrcOut,
                                        const ProgressCb &progress,
                                        const std::atomic_bool *abortFlag, QString *errorOut)
{
    if (data.isEmpty())
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("Write payload is empty");
        }
        return false;
    }

    const uint32_t totalLen = static_cast<uint32_t>(data.size());
    const QByteArray req =
        buildSpiWriteStreamReq(progOp, addrBytes, pageSize, wipTimeoutMs, addr, totalLen);
    if (!transport.bulkWrite(req, 2000, nullptr, errorOut))
    {
        return false;
    }

    const uint16_t mps = qMax<uint16_t>(64U, transport.maxPacketSize());
    QByteArray readyPkt;
    if (!transport.bulkRead(readyPkt, qMax<int>(mps, 512), 4000, errorOut))
    {
        return false;
    }

    if (readyPkt.size() == 11 &&
        static_cast<uint8_t>(readyPkt[0]) == kVendorCmdProg &&
        static_cast<uint8_t>(readyPkt[1]) == SubSpiWriteStream &&
        static_cast<uint8_t>(readyPkt[2]) != Ok)
    {
        checkProgReplyHeader(readyPkt, SubSpiWriteStream, 11, errorOut);
        return false;
    }

    if (!checkProgReplyHeader(readyPkt, SubSpiWriteStream, 5, errorOut))
    {
        return false;
    }
    const uint16_t chunkSize = qMax<uint16_t>(64U, readU16Le(readyPkt, 3));

    // Strictly submit min(remaining, chunkSize) per Bulk-OUT without extra ZLP between chunks
    uint32_t sent = 0U;
    while (sent < totalLen)
    {
        if (isAborted(abortFlag))
        {
            if (errorOut)
            {
                *errorOut = QStringLiteral("SPI write aborted");
            }
            return false;
        }
        const uint32_t n = qMin<uint32_t>(totalLen - sent, chunkSize);
        const QByteArray slice =
            QByteArray::fromRawData(data.constData() + sent, static_cast<qsizetype>(n));
        if (!transport.bulkWrite(slice, 10000, nullptr, errorOut))
        {
            return false;
        }
        sent += n;
        if (progress)
        {
            progress(sent, totalLen);
        }
    }

    QByteArray endPkt;
    if (!transport.bulkRead(endPkt, qMax<int>(mps, 512), 10000, errorOut))
    {
        return false;
    }
    if (!checkProgReplyHeader(endPkt, SubSpiWriteStream, 11, errorOut))
    {
        return false;
    }

    const uint32_t bytesDone = readU32Le(endPkt, 3);
    const uint32_t devCrc = readU32Le(endPkt, 7);
    if (deviceCrcOut)
    {
        *deviceCrcOut = devCrc;
    }
    if (bytesDone != totalLen)
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("SPI write byte count mismatch (%1 vs %2)")
                            .arg(bytesDone)
                            .arg(totalLen);
        }
        return false;
    }
    const uint32_t hostCrc =
        calcIeeeCrc32(reinterpret_cast<const uint8_t *>(data.constData()),
                      static_cast<size_t>(data.size()));
    if (hostCrc != devCrc)
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("SPI write USB CRC32 mismatch");
        }
        return false;
    }
    return true;
}

bool ProgrammerProtocol::spiErase(UsbBulkTransport &transport, uint8_t eraseOp, uint8_t addrBytes,
                                  uint32_t addr, uint32_t timeoutMs, QString *errorOut)
{
    const QByteArray req = buildSpiEraseReq(eraseOp, addrBytes, addr, timeoutMs);
    QByteArray resp;
    const int usbTimeout = static_cast<int>(qMax<uint32_t>(timeoutMs, 5000U) + 3000U);
    if (!transport.transferPacket(req, resp, usbTimeout, errorOut))
    {
        return false;
    }
    return checkProgReplyHeader(resp, SubSpiErase, 3, errorOut);
}

int ProgrammerProtocol::calcSpiCrcTimeoutMs(uint32_t totalLen, uint32_t clkHz)
{
    const uint32_t safeClk = qMax<uint32_t>(clkHz, 100000U);
    // Conservative 2x margin (16 SPI clocks per byte) + 15 s USB/overhead budget, clamped to [15s, 600s]
    const double estMs = (static_cast<double>(totalLen) * 16.0 * 1000.0) / static_cast<double>(safeClk);
    return static_cast<int>(qBound<double>(15000.0, estMs + 15000.0, 600000.0));
}

bool ProgrammerProtocol::spiCrc32(UsbBulkTransport &transport, uint8_t readOp, uint8_t addrBytes,
                                  uint8_t dummyBytes, uint32_t addr, uint32_t totalLen,
                                  uint32_t &crcOut, QString *errorOut, int timeoutMs)
{
    const QByteArray req = buildSpiCrc32Req(readOp, addrBytes, dummyBytes, addr, totalLen);
    QByteArray resp;
    if (!transport.transferPacket(req, resp, qMax(timeoutMs, 15000), errorOut))
    {
        return false;
    }
    if (!checkProgReplyHeader(resp, SubSpiCrc32, 7, errorOut))
    {
        return false;
    }
    crcOut = readU32Le(resp, 3);
    return true;
}

uint32_t ProgrammerProtocol::spiSecurityRegAddr(uint8_t regIndex)
{
    if (regIndex < 1U || regIndex > 3U)
    {
        return 0U;
    }
    return static_cast<uint32_t>(regIndex) << 12;
}

bool ProgrammerProtocol::spiReadUniqueId(UsbBulkTransport &transport, QByteArray &uidOut,
                                         QString *errorOut)
{
    uidOut.clear();
    if (!spiWaitWipReady(transport, 1000, nullptr, errorOut))
    {
        return false;
    }
    QByteArray tx(5, '\0');
    tx[0] = static_cast<char>(0x4BU);
    return spiXfer(transport, false, tx, 16, uidOut, errorOut);
}

bool ProgrammerProtocol::spiReadSecurityReg(UsbBulkTransport &transport, uint8_t regIndex,
                                            uint16_t len, QByteArray &dataOut, QString *errorOut)
{
    dataOut.clear();
    if (regIndex < 1U || regIndex > 3U || len == 0U || len > 256U)
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("Invalid security register index (%1) or length (%2)")
                            .arg(regIndex)
                            .arg(len);
        }
        return false;
    }
    if (!spiWaitWipReady(transport, 1000, nullptr, errorOut))
    {
        return false;
    }
    const uint32_t addr = spiSecurityRegAddr(regIndex);
    QByteArray tx(5, '\0');
    tx[0] = static_cast<char>(0x48U);
    tx[1] = static_cast<char>((addr >> 16) & 0xFFU);
    tx[2] = static_cast<char>((addr >> 8) & 0xFFU);
    tx[3] = static_cast<char>(addr & 0xFFU);
    tx[4] = static_cast<char>(0x00U); // 8 dummy clocks
    return spiXfer(transport, false, tx, len, dataOut, errorOut);
}

bool ProgrammerProtocol::spiEraseSecurityReg(UsbBulkTransport &transport, uint8_t regIndex,
                                             QString *errorOut)
{
    if (regIndex < 1U || regIndex > 3U)
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("Invalid security register index (%1)").arg(regIndex);
        }
        return false;
    }
    if (!spiWaitWipReady(transport, 1000, nullptr, errorOut))
    {
        return false;
    }
    QByteArray rx;
    if (!spiXfer(transport, false, QByteArray(1, static_cast<char>(0x06U)), 0, rx, errorOut))
    {
        return false;
    }
    const uint32_t addr = spiSecurityRegAddr(regIndex);
    QByteArray tx(4, '\0');
    tx[0] = static_cast<char>(0x44U);
    tx[1] = static_cast<char>((addr >> 16) & 0xFFU);
    tx[2] = static_cast<char>((addr >> 8) & 0xFFU);
    tx[3] = static_cast<char>(addr & 0xFFU);
    if (!spiXfer(transport, false, tx, 0, rx, errorOut))
    {
        return false;
    }
    return spiWaitWipReady(transport, 2000, nullptr, errorOut);
}

bool ProgrammerProtocol::spiWriteSecurityReg(UsbBulkTransport &transport, uint8_t regIndex,
                                             const QByteArray &data, QString *errorOut)
{
    if (regIndex < 1U || regIndex > 3U || data.isEmpty() || data.size() > 256)
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("Invalid security register index (%1) or size (%2)")
                            .arg(regIndex)
                            .arg(data.size());
        }
        return false;
    }
    if (!spiWaitWipReady(transport, 1000, nullptr, errorOut))
    {
        return false;
    }
    QByteArray rx;
    if (!spiXfer(transport, false, QByteArray(1, static_cast<char>(0x06U)), 0, rx, errorOut))
    {
        return false;
    }
    const uint32_t addr = spiSecurityRegAddr(regIndex);
    QByteArray tx;
    tx.reserve(4 + data.size());
    tx.append(static_cast<char>(0x42U));
    tx.append(static_cast<char>((addr >> 16) & 0xFFU));
    tx.append(static_cast<char>((addr >> 8) & 0xFFU));
    tx.append(static_cast<char>(addr & 0xFFU));
    tx.append(data);
    if (!spiXfer(transport, false, tx, 0, rx, errorOut))
    {
        return false;
    }
    if (!spiWaitWipReady(transport, 2000, nullptr, errorOut))
    {
        return false;
    }

    QByteArray readback;
    if (!spiReadSecurityReg(transport, regIndex, static_cast<uint16_t>(data.size()), readback,
                            errorOut))
    {
        return false;
    }
    if (readback != data)
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral(
                "Security Register #%1 verify mismatch after program. "
                "The register may be OTP-locked (LB1..LB3) or require erase (0x44) before writing.")
                            .arg(regIndex);
        }
        return false;
    }
    return true;
}

bool ProgrammerProtocol::i2cXfer(UsbBulkTransport &transport, uint8_t dev7b,
                                 const QByteArray &txData, uint16_t rxLen,
                                 QByteArray &rxOut, QString *errorOut)
{
    rxOut.clear();
    if (txData.size() > 496 || rxLen > 496U)
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("I2C transfer length exceeds 496-byte firmware limit");
        }
        return false;
    }
    QByteArray resp;
    if (!transport.transferPacket(buildI2cXferReq(dev7b, txData, rxLen), resp, 2000, errorOut))
    {
        return false;
    }
    if (!checkProgReplyHeader(resp, SubI2cXfer, 5, errorOut))
    {
        return false;
    }
    const uint16_t actualLen = readU16Le(resp, 3);
    if (resp.size() < 5 + actualLen)
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("Truncated I2C_XFER payload");
        }
        return false;
    }
    rxOut = resp.mid(5, actualLen);
    return true;
}

bool ProgrammerProtocol::i2cProbe(UsbBulkTransport &transport, uint8_t dev7b, bool &ackedOut,
                                  QString *errorOut)
{
    QByteArray resp;
    if (!transport.transferPacket(buildI2cXferReq(dev7b, QByteArray(), 0), resp, 1500, errorOut))
    {
        return false;
    }
    if (resp.size() < 3 || static_cast<uint8_t>(resp[0]) != kVendorCmdProg ||
        static_cast<uint8_t>(resp[1]) != SubI2cXfer)
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("Invalid I2C probe response");
        }
        return false;
    }
    const uint8_t st = static_cast<uint8_t>(resp[2]);
    if (st == Ok)
    {
        ackedOut = true;
        return true;
    }
    if (st == ErrNack)
    {
        ackedOut = false;
        return true;
    }
    if (errorOut)
    {
        *errorOut = statusToString(st);
    }
    return false;
}

bool ProgrammerProtocol::i2cScanBus(UsbBulkTransport &transport, QVector<uint8_t> &ackedAddrsOut,
                                    QString *errorOut)
{
    ackedAddrsOut.clear();
    for (uint8_t addr = 0x08U; addr <= 0x77U; ++addr)
    {
        bool acked = false;
        if (!i2cProbe(transport, addr, acked, errorOut))
        {
            return false;
        }
        if (acked)
        {
            ackedAddrsOut.push_back(addr);
        }
    }
    return true;
}

bool ProgrammerProtocol::i2cReadRange(UsbBulkTransport &transport, uint8_t dev7b, uint8_t addrBytes,
                                      uint8_t blkBits, uint32_t memAddr, uint32_t totalLen,
                                      QByteArray &dataOut, const ProgressCb &progress,
                                      const std::atomic_bool *abortFlag, QString *errorOut)
{
    dataOut.clear();
    dataOut.reserve(static_cast<qsizetype>(totalLen));
    uint32_t done = 0U;
    while (done < totalLen)
    {
        if (isAborted(abortFlag))
        {
            if (errorOut)
            {
                *errorOut = QStringLiteral("I2C read aborted");
            }
            return false;
        }
        const uint16_t chunkLen = static_cast<uint16_t>(qMin<uint32_t>(496U, totalLen - done));
        QByteArray resp;
        if (!transport.transferPacket(
                buildI2cReadReq(dev7b, addrBytes, blkBits, memAddr + done, chunkLen), resp, 3000,
                errorOut))
        {
            return false;
        }
        if (!checkProgReplyHeader(resp, SubI2cRead, 5, errorOut))
        {
            return false;
        }
        const uint16_t actual = readU16Le(resp, 3);
        if (resp.size() < 5 + actual)
        {
            if (errorOut)
            {
                *errorOut = QStringLiteral("Truncated I2C_READ payload");
            }
            return false;
        }
        dataOut.append(resp.constData() + 5, actual);
        done += actual;
        if (progress)
        {
            progress(done, totalLen);
        }
    }
    return true;
}

bool ProgrammerProtocol::i2cWriteRange(UsbBulkTransport &transport, uint8_t dev7b,
                                       uint8_t addrBytes, uint8_t blkBits, uint16_t pageSize,
                                       uint16_t ackTimeoutMs, uint32_t memAddr,
                                       const QByteArray &data, const ProgressCb &progress,
                                       const std::atomic_bool *abortFlag, QString *errorOut)
{
    const uint32_t totalLen = static_cast<uint32_t>(data.size());
    uint32_t done = 0U;
    while (done < totalLen)
    {
        if (isAborted(abortFlag))
        {
            if (errorOut)
            {
                *errorOut = QStringLiteral("I2C write aborted");
            }
            return false;
        }
        const uint32_t chunkLen = qMin<uint32_t>(480U, totalLen - done);
        const QByteArray slice =
            QByteArray::fromRawData(data.constData() + done, static_cast<qsizetype>(chunkLen));
        QByteArray resp;
        if (!transport.transferPacket(
                buildI2cWriteReq(dev7b, addrBytes, blkBits, pageSize, ackTimeoutMs,
                                 memAddr + done, slice),
                resp, 10000, errorOut))
        {
            return false;
        }
        if (!checkProgReplyHeader(resp, SubI2cWrite, 5, errorOut))
        {
            return false;
        }
        done += chunkLen;
        if (progress)
        {
            progress(done, totalLen);
        }
    }
    return true;
}

bool ProgrammerProtocol::i2cCrc32(UsbBulkTransport &transport, uint8_t dev7b, uint8_t addrBytes,
                                  uint8_t blkBits, uint32_t memAddr, uint32_t totalLen,
                                  uint32_t &crcOut, QString *errorOut)
{
    QByteArray resp;
    if (!transport.transferPacket(buildI2cCrc32Req(dev7b, addrBytes, blkBits, memAddr, totalLen),
                                  resp, 30000, errorOut))
    {
        return false;
    }
    if (!checkProgReplyHeader(resp, SubI2cCrc32, 7, errorOut))
    {
        return false;
    }
    crcOut = readU32Le(resp, 3);
    return true;
}

bool ProgrammerProtocol::mwCmd(UsbBulkTransport &transport, uint8_t addrBits, bool org16Bit,
                               MwOp op, uint16_t data, uint16_t timeoutMs, QString *errorOut)
{
    QByteArray resp;
    if (!transport.transferPacket(
            buildMwCmdReq(addrBits, org16Bit, static_cast<uint8_t>(op), data, timeoutMs), resp,
            3000, errorOut))
    {
        return false;
    }
    return checkProgReplyHeader(resp, SubMwCmd, 3, errorOut);
}

bool ProgrammerProtocol::mwReadRange(UsbBulkTransport &transport, uint8_t addrBits, bool org16Bit,
                                     uint32_t totalBytes, QByteArray &dataOut,
                                     const ProgressCb &progress,
                                     const std::atomic_bool *abortFlag, QString *errorOut)
{
    const uint32_t unitBytes = org16Bit ? 2U : 1U;
    const uint32_t totalUnits = totalBytes / unitBytes;
    const uint32_t maxUnitsPerReq = 496U / unitBytes;

    dataOut.clear();
    dataOut.reserve(static_cast<qsizetype>(totalBytes));
    uint32_t unitsDone = 0U;
    while (unitsDone < totalUnits)
    {
        if (isAborted(abortFlag))
        {
            if (errorOut)
            {
                *errorOut = QStringLiteral("Microwire read aborted");
            }
            return false;
        }
        const uint16_t count =
            static_cast<uint16_t>(qMin<uint32_t>(maxUnitsPerReq, totalUnits - unitsDone));
        QByteArray resp;
        if (!transport.transferPacket(
                buildMwReadReq(addrBits, org16Bit, static_cast<uint16_t>(unitsDone), count), resp,
                3000, errorOut))
        {
            return false;
        }
        if (!checkProgReplyHeader(resp, SubMwRead, 5, errorOut))
        {
            return false;
        }
        const uint16_t byteLen = readU16Le(resp, 3);
        if (resp.size() < 5 + byteLen)
        {
            if (errorOut)
            {
                *errorOut = QStringLiteral("Truncated MW_READ payload");
            }
            return false;
        }
        dataOut.append(resp.constData() + 5, byteLen);
        unitsDone += count;
        if (progress)
        {
            progress(unitsDone * unitBytes, totalBytes);
        }
    }
    return true;
}

bool ProgrammerProtocol::mwWriteRange(UsbBulkTransport &transport, uint8_t addrBits, bool org16Bit,
                                      uint16_t timeoutMs, const QByteArray &data,
                                      const ProgressCb &progress,
                                      const std::atomic_bool *abortFlag, QString *errorOut)
{
    if (!mwCmd(transport, addrBits, org16Bit, MwEwen, 0, timeoutMs, errorOut))
    {
        return false;
    }

    const uint32_t unitBytes = org16Bit ? 2U : 1U;
    const uint32_t totalBytes = static_cast<uint32_t>(data.size());
    const uint32_t totalUnits = totalBytes / unitBytes;
    const uint32_t maxUnitsPerReq = 480U / unitBytes;

    uint32_t unitsDone = 0U;
    while (unitsDone < totalUnits)
    {
        if (isAborted(abortFlag))
        {
            (void)mwCmd(transport, addrBits, org16Bit, MwEwds, 0, timeoutMs, nullptr);
            if (errorOut)
            {
                *errorOut = QStringLiteral("Microwire write aborted");
            }
            return false;
        }
        const uint16_t count =
            static_cast<uint16_t>(qMin<uint32_t>(maxUnitsPerReq, totalUnits - unitsDone));
        const uint32_t byteOff = unitsDone * unitBytes;
        const uint32_t byteLen = static_cast<uint32_t>(count) * unitBytes;
        const QByteArray slice =
            QByteArray::fromRawData(data.constData() + byteOff, static_cast<qsizetype>(byteLen));

        QByteArray resp;
        if (!transport.transferPacket(
                buildMwWriteReq(addrBits, org16Bit, static_cast<uint16_t>(unitsDone), count,
                                timeoutMs, slice),
                resp, 15000, errorOut))
        {
            (void)mwCmd(transport, addrBits, org16Bit, MwEwds, 0, timeoutMs, nullptr);
            return false;
        }
        if (!checkProgReplyHeader(resp, SubMwWrite, 5, errorOut))
        {
            (void)mwCmd(transport, addrBits, org16Bit, MwEwds, 0, timeoutMs, nullptr);
            return false;
        }
        unitsDone += count;
        if (progress)
        {
            progress(unitsDone * unitBytes, totalBytes);
        }
    }

    return mwCmd(transport, addrBits, org16Bit, MwEwds, 0, timeoutMs, errorOut);
}

bool ProgrammerProtocol::mwEraseAll(UsbBulkTransport &transport, uint8_t addrBits, bool org16Bit,
                                    uint16_t timeoutMs, QString *errorOut)
{
    if (!mwCmd(transport, addrBits, org16Bit, MwEwen, 0, timeoutMs, errorOut))
    {
        return false;
    }
    const bool ok = mwCmd(transport, addrBits, org16Bit, MwEral, 0, timeoutMs, errorOut);
    (void)mwCmd(transport, addrBits, org16Bit, MwEwds, 0, timeoutMs, nullptr);
    return ok;
}

bool ProgrammerProtocol::mwCrc32(UsbBulkTransport &transport, uint8_t addrBits, bool org16Bit,
                                 uint16_t startAddr, uint16_t count, uint32_t &crcOut,
                                 QString *errorOut)
{
    QByteArray resp;
    if (!transport.transferPacket(buildMwCrc32Req(addrBits, org16Bit, startAddr, count), resp,
                                  15000, errorOut))
    {
        return false;
    }
    if (!checkProgReplyHeader(resp, SubMwCrc32, 7, errorOut))
    {
        return false;
    }
    crcOut = readU32Le(resp, 3);
    return true;
}

bool ProgrammerProtocol::isdXfer(UsbBulkTransport &transport, uint8_t flags,
                                 const QByteArray &txData, QByteArray &rxDataOut,
                                 uint8_t *rdyPinOut, QString *errorOut, int timeoutMs)
{
    rxDataOut.clear();
    if (txData.isEmpty() || txData.size() > 496)
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("Invalid ISD2360 transfer length (%1)").arg(txData.size());
        }
        return false;
    }

    QByteArray resp;
    if (!transport.transferPacket(buildIsdXferReq(flags, txData), resp, timeoutMs, errorOut))
    {
        return false;
    }
    if (resp.size() >= 4 && static_cast<uint8_t>(resp[0]) == kVendorCmdProg &&
        static_cast<uint8_t>(resp[1]) == SubIsdXfer && rdyPinOut)
    {
        *rdyPinOut = static_cast<uint8_t>(resp[3]);
    }
    if (!checkProgReplyHeader(resp, SubIsdXfer, 6, errorOut))
    {
        return false;
    }
    const uint16_t actualLen = readU16Le(resp, 4);
    if (resp.size() < 6 + actualLen)
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("Truncated ISD2360 XFER response");
        }
        return false;
    }
    rxDataOut = resp.mid(6, actualLen);
    return true;
}

bool ProgrammerProtocol::isdWaitStatus(UsbBulkTransport &transport, uint8_t mask, uint8_t expect,
                                       uint32_t timeoutMs, uint8_t *isdStatusOut,
                                       uint8_t pollCmd, QString *errorOut)
{
    QByteArray resp;
    const int usbTimeout = qMax<int>(3000, static_cast<int>(timeoutMs) + 2000);
    if (!transport.transferPacket(buildIsdWaitStatusReq(pollCmd, mask, expect, timeoutMs), resp,
                                  usbTimeout, errorOut))
    {
        return false;
    }
    if (resp.size() >= 4 && static_cast<uint8_t>(resp[0]) == kVendorCmdProg &&
        static_cast<uint8_t>(resp[1]) == SubIsdWaitStatus && isdStatusOut)
    {
        *isdStatusOut = static_cast<uint8_t>(resp[3]);
    }
    return checkProgReplyHeader(resp, SubIsdWaitStatus, 4, errorOut);
}

bool ProgrammerProtocol::isdReadStatus(UsbBulkTransport &transport, uint8_t &statusByteOut,
                                       uint8_t *rdyPinOut, QString *errorOut)
{
    QByteArray rx;
    const QByteArray tx = QByteArray::fromRawData("\x40\x00", 2);
    if (!isdXfer(transport, IsdFlagNone, tx, rx, rdyPinOut, errorOut))
    {
        return false;
    }
    if (rx.size() < 1)
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("Empty ISD2360 READ_STATUS response");
        }
        return false;
    }
    statusByteOut = static_cast<uint8_t>(rx[0]);
    return true;
}

bool ProgrammerProtocol::isdReadInt(UsbBulkTransport &transport, uint8_t &statusOut,
                                    uint8_t &intOut, QString *errorOut)
{
    QByteArray rx;
    const QByteArray tx = QByteArray::fromRawData("\x46\x00", 2);
    if (!isdXfer(transport, IsdFlagNone, tx, rx, nullptr, errorOut))
    {
        return false;
    }
    if (rx.size() < 2)
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("Short ISD2360 READ_INT response");
        }
        return false;
    }
    statusOut = static_cast<uint8_t>(rx[0]);
    intOut = static_cast<uint8_t>(rx[1]);
    return true;
}

bool ProgrammerProtocol::isdSimpleCmd(UsbBulkTransport &transport, uint8_t cmd, bool waitRdy,
                                      QString *errorOut)
{
    QByteArray rx;
    const QByteArray tx(1, static_cast<char>(cmd));
    return isdXfer(transport, waitRdy ? IsdFlagWaitRdy : IsdFlagNone, tx, rx, nullptr, errorOut);
}

bool ProgrammerProtocol::isdStopAndWaitIdle(UsbBulkTransport &transport, uint32_t timeoutMs,
                                            QString *errorOut)
{
    if (!isdSimpleCmd(transport, 0x2AU, false, errorOut))
    {
        return false;
    }
    uint8_t st = 0U;
    if (!isdWaitStatus(transport, 0x0FU, 0x00U, timeoutMs, &st, 0x40U, errorOut))
    {
        return false;
    }
    uint8_t intr = 0U;
    (void)isdReadInt(transport, st, intr, nullptr);
    return true;
}

bool ProgrammerProtocol::isdPowerUpAndInit(UsbBulkTransport &transport, bool useHardwareRdy,
                                           QString *errorOut)
{
    if (!isdSimpleCmd(transport, 0x10U, false, errorOut))
    {
        return false;
    }
    QThread::msleep(20);
    uint8_t st = 0;
    // Wait until PD (bit 7) and CMD_BSY (bit 0) clear
    if (!isdWaitStatus(transport, 0x81U, 0x00U, 1000U, &st, 0x40U, errorOut))
    {
        if (useHardwareRdy)
        {
            return false;
        }
    }
    uint8_t intr = 0;
    (void)isdReadInt(transport, st, intr, nullptr);
    return true;
}

bool ProgrammerProtocol::isdReadId(UsbBulkTransport &transport, IsdChipId &idOut, bool waitRdy,
                                   QString *errorOut)
{
    idOut = IsdChipId{};
    QByteArray tx(5, '\0');
    tx[0] = static_cast<char>(0x48U);
    QByteArray rx;
    if (!isdXfer(transport, waitRdy ? IsdFlagWaitRdy : IsdFlagNone, tx, rx, nullptr, errorOut))
    {
        return false;
    }
    if (rx.size() < 5)
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("Short ISD2360 READ_ID response (%1 bytes)").arg(rx.size());
        }
        return false;
    }
    idOut.statusByte = static_cast<uint8_t>(rx[0]);
    idOut.partId = static_cast<uint8_t>(rx[1]);
    idOut.manId = static_cast<uint8_t>(rx[2]);
    idOut.memType = static_cast<uint8_t>(rx[3]);
    idOut.devId = static_cast<uint8_t>(rx[4]);

    const bool allZero =
        (idOut.partId == 0x00U && idOut.manId == 0x00U && idOut.memType == 0x00U &&
         idOut.devId == 0x00U);
    const bool allFf =
        (idOut.partId == 0xFFU && idOut.manId == 0xFFU && idOut.memType == 0xFFU &&
         idOut.devId == 0xFFU);
    if (allZero || allFf)
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral(
                            "No ISD2360 chip detected (READ_ID returned %1)")
                            .arg(allZero ? QStringLiteral("0x00") : QStringLiteral("0xFF"));
        }
        return false;
    }

    // ISD2360 family: 256 KB (64 x 4KB sectors) default; larger/smaller variants mapped by DevID
    idOut.flashSizeBytes = 256U * 1024U;
    if (idOut.partId == 0x05U && idOut.manId == 0xEFU && idOut.memType == 0x20U &&
        idOut.devId == 0x60U)
    {
        idOut.flashSizeBytes = 256U * 1024U;
        idOut.modelName = QStringLiteral("ISD2360 (256 KB)");
    }
    else if (idOut.devId == 0x11U)
    {
        idOut.flashSizeBytes = 128U * 1024U;
        idOut.modelName = QStringLiteral("ISD2360-1M (128 KB)");
    }
    else if (idOut.devId == 0x13U)
    {
        idOut.flashSizeBytes = 512U * 1024U;
        idOut.modelName = QStringLiteral("ISD2360-4M (512 KB)");
    }
    else if (idOut.devId == 0x14U)
    {
        idOut.flashSizeBytes = 1024U * 1024U;
        idOut.modelName = QStringLiteral("ISD2360-8M (1 MB)");
    }
    else if (idOut.partId == 0x03U && idOut.manId == 0xEFU)
    {
        idOut.modelName = QStringLiteral("ISD2360 (256 KB)");
    }
    else
    {
        idOut.modelName = QStringLiteral("ISD236x (%1 %2 %3 %4)")
                              .arg(idOut.partId, 2, 16, QLatin1Char('0'))
                              .arg(idOut.manId, 2, 16, QLatin1Char('0'))
                              .arg(idOut.memType, 2, 16, QLatin1Char('0'))
                              .arg(idOut.devId, 2, 16, QLatin1Char('0'))
                              .toUpper();
    }
    return true;
}

bool ProgrammerProtocol::isdChipErase(UsbBulkTransport &transport, uint32_t timeoutMs,
                                      QString *errorOut)
{
    if (!isdStopAndWaitIdle(transport, 1000U, errorOut))
    {
        return false;
    }
    QByteArray rx;
    const QByteArray tx = QByteArray::fromRawData("\x26\x01", 2);
    if (!isdXfer(transport, IsdFlagNone, tx, rx, nullptr, errorOut))
    {
        return false;
    }
    QThread::msleep(5);
    if (!isdWaitStatus(transport, 0x41U, 0x40U, timeoutMs, nullptr, 0x40U, errorOut))
    {
        return false;
    }
    uint8_t st = 0;
    uint8_t intr = 0;
    (void)isdReadInt(transport, st, intr, nullptr);
    return true;
}

bool ProgrammerProtocol::isdEraseRange(UsbBulkTransport &transport, uint32_t startAddr,
                                       uint32_t endAddr, uint32_t timeoutMs, QString *errorOut)
{
    QByteArray tx(7, '\0');
    tx[0] = static_cast<char>(0x24U);
    tx[1] = static_cast<char>((startAddr >> 16) & 0xFFU);
    tx[2] = static_cast<char>((startAddr >> 8) & 0xFFU);
    tx[3] = static_cast<char>(startAddr & 0xFFU);
    tx[4] = static_cast<char>((endAddr >> 16) & 0xFFU);
    tx[5] = static_cast<char>((endAddr >> 8) & 0xFFU);
    tx[6] = static_cast<char>(endAddr & 0xFFU);

    QByteArray rx;
    if (!isdXfer(transport, IsdFlagWaitRdy, tx, rx, nullptr, errorOut))
    {
        return false;
    }
    if (!isdWaitStatus(transport, 0x01U, 0x00U, timeoutMs, nullptr, 0x40U, errorOut))
    {
        return false;
    }
    uint8_t st = 0;
    uint8_t intr = 0;
    (void)isdReadInt(transport, st, intr, nullptr);
    return true;
}

bool ProgrammerProtocol::isdReadCfgReg(UsbBulkTransport &transport, uint8_t regAddr, uint8_t len,
                                       QByteArray &valsOut, bool waitRdy, QString *errorOut)
{
    valsOut.clear();
    if (len == 0U || len > 128U)
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("Invalid ISD2360 CFG read length (%1)").arg(len);
        }
        return false;
    }
    QByteArray tx(2 + len, '\0');
    tx[0] = static_cast<char>(0xBAU);
    tx[1] = static_cast<char>(regAddr);
    QByteArray rx;
    if (!isdXfer(transport, waitRdy ? IsdFlagWaitRdy : IsdFlagNone, tx, rx, nullptr, errorOut))
    {
        return false;
    }
    if (rx.size() < 2 + len)
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("Short ISD2360 RD_CFG_REG response");
        }
        return false;
    }
    valsOut = rx.mid(2, len);
    return true;
}

bool ProgrammerProtocol::isdWriteCfgReg(UsbBulkTransport &transport, uint8_t regAddr,
                                        const QByteArray &vals, bool waitRdy, QString *errorOut)
{
    if (vals.isEmpty() || vals.size() > 128)
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("Invalid ISD2360 CFG write length (%1)").arg(vals.size());
        }
        return false;
    }
    QByteArray tx;
    tx.reserve(2 + vals.size());
    tx.append(static_cast<char>(0xB8U));
    tx.append(static_cast<char>(regAddr));
    tx.append(vals);
    QByteArray rx;
    return isdXfer(transport, waitRdy ? IsdFlagWaitRdy : IsdFlagNone, tx, rx, nullptr, errorOut);
}

bool ProgrammerProtocol::isdEnableRdyPin(UsbBulkTransport &transport, QString *errorOut)
{
    uint8_t st = 0U;
    uint8_t intr = 0U;
    (void)isdReadInt(transport, st, intr, nullptr);

    QByteArray af1Bytes;
    QByteArray af0Bytes;
    if (!isdReadCfgReg(transport, 0x1EU, 1U, af1Bytes, false, errorOut) ||
        !isdReadCfgReg(transport, 0x1FU, 1U, af0Bytes, false, errorOut))
    {
        return false;
    }

    const uint8_t origAf1 = static_cast<uint8_t>(static_cast<uint8_t>(af1Bytes[0]) & 0x3FU);
    const uint8_t origAf0 = static_cast<uint8_t>(static_cast<uint8_t>(af0Bytes[0]) & 0x3FU);
    const uint8_t newAf1 = static_cast<uint8_t>(origAf1 & ~0x10U);
    const uint8_t newAf0 = static_cast<uint8_t>(origAf0 | 0x10U);

    if (newAf1 != origAf1)
    {
        const QByteArray val(1, static_cast<char>(newAf1));
        if (!isdWriteCfgReg(transport, 0x1EU, val, false, errorOut))
        {
            return false;
        }
    }
    if (newAf0 != origAf0)
    {
        const QByteArray val(1, static_cast<char>(newAf0));
        if (!isdWriteCfgReg(transport, 0x1FU, val, false, errorOut))
        {
            return false;
        }
    }
    (void)isdReadInt(transport, st, intr, nullptr);
    return true;
}

bool ProgrammerProtocol::isdPlayVp(UsbBulkTransport &transport, uint16_t vpIndex, bool waitRdy,
                                   QString *errorOut)
{
    QByteArray tx(3, '\0');
    tx[0] = static_cast<char>(0xA6U);
    tx[1] = static_cast<char>((vpIndex >> 8) & 0xFFU);
    tx[2] = static_cast<char>(vpIndex & 0xFFU);
    QByteArray rx;
    return isdXfer(transport, waitRdy ? IsdFlagWaitRdy : IsdFlagNone, tx, rx, nullptr, errorOut);
}

bool ProgrammerProtocol::isdExeVm(UsbBulkTransport &transport, uint16_t vmIndex, bool waitRdy,
                                  QString *errorOut)
{
    QByteArray tx(3, '\0');
    tx[0] = static_cast<char>(0xB0U);
    tx[1] = static_cast<char>((vmIndex >> 8) & 0xFFU);
    tx[2] = static_cast<char>(vmIndex & 0xFFU);
    QByteArray rx;
    return isdXfer(transport, waitRdy ? IsdFlagWaitRdy : IsdFlagNone, tx, rx, nullptr, errorOut);
}

bool ProgrammerProtocol::isdReadStream(UsbBulkTransport &transport, uint8_t flags,
                                       uint16_t addrDelayUs, uint16_t timeoutMs, uint32_t addr,
                                       uint32_t totalLen, QByteArray &dataOut,
                                       uint32_t *deviceCrcOut, const ProgressCb &progress,
                                       const std::atomic_bool *abortFlag, QString *errorOut)
{
    if (totalLen == 0U)
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("totalLen must be > 0");
        }
        return false;
    }

    const QByteArray req =
        buildIsdReadStreamReq(0xA2U, 3U, flags, addrDelayUs, timeoutMs, addr, totalLen);
    if (!transport.bulkWrite(req, 2000, nullptr, errorOut))
    {
        return false;
    }

    const uint16_t mps = qMax<uint16_t>(64U, transport.maxPacketSize());
    QByteArray readyPkt;
    if (!transport.bulkRead(readyPkt, qMax<int>(mps, 512), 4000, errorOut))
    {
        return false;
    }

    if (readyPkt.size() == 13 && static_cast<uint8_t>(readyPkt[0]) == kVendorCmdProg &&
        static_cast<uint8_t>(readyPkt[1]) == SubIsdReadStream &&
        static_cast<uint8_t>(readyPkt[2]) != Ok)
    {
        checkProgReplyHeader(readyPkt, SubIsdReadStream, 13, errorOut);
        return false;
    }
    if (!checkProgReplyHeader(readyPkt, SubIsdReadStream, 5, errorOut))
    {
        return false;
    }

    const uint16_t chunkSize = qMax<uint16_t>(mps, readU16Le(readyPkt, 3));
    if (readyPkt.size() == mps)
    {
        QByteArray zlp;
        (void)transport.bulkRead(zlp, mps, 100, nullptr);
    }

    dataOut.clear();
    dataOut.reserve(static_cast<qsizetype>(totalLen));
    const uint32_t readBlockCap = qMax<uint32_t>(chunkSize, 2048U);

    while (static_cast<uint32_t>(dataOut.size()) < totalLen)
    {
        if (isAborted(abortFlag))
        {
            if (errorOut)
            {
                *errorOut = QStringLiteral("ISD2360 read cancelled by user");
            }
            return false;
        }
        const uint32_t remaining = totalLen - static_cast<uint32_t>(dataOut.size());
        const uint32_t want = qMin(remaining, readBlockCap);
        const int askLen = static_cast<int>(((want + mps - 1U) / mps) * mps);
        QByteArray chunk;
        if (!transport.bulkRead(chunk, askLen, 6000, errorOut))
        {
            return false;
        }
        if (chunk.isEmpty())
        {
            continue;
        }
        const int take = qMin(chunk.size(), static_cast<int>(remaining));
        dataOut.append(chunk.constData(), take);
        if (progress)
        {
            progress(static_cast<uint32_t>(dataOut.size()), totalLen);
        }
    }

    QByteArray endPkt;
    for (int attempt = 0; attempt < 2; ++attempt)
    {
        if (!transport.bulkRead(endPkt, qMax<int>(mps, 512), 4000, errorOut))
        {
            return false;
        }
        if (!endPkt.isEmpty())
        {
            break;
        }
    }
    if (!checkProgReplyHeader(endPkt, SubIsdReadStream, 13, errorOut))
    {
        if (endPkt.size() >= 13 && static_cast<uint8_t>(endPkt[2]) == ErrChip && errorOut)
        {
            *errorOut += QStringLiteral(" (STATUS=0x%1, INT=0x%2)")
                             .arg(static_cast<uint8_t>(endPkt[11]), 2, 16, QLatin1Char('0'))
                             .arg(static_cast<uint8_t>(endPkt[12]), 2, 16, QLatin1Char('0'));
        }
        return false;
    }

    const uint32_t bytesDone = readU32Le(endPkt, 3);
    const uint32_t devCrc = readU32Le(endPkt, 7);
    if (deviceCrcOut)
    {
        *deviceCrcOut = devCrc;
    }
    if (bytesDone != totalLen)
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("ISD2360 read byte count mismatch (%1 vs %2)")
                            .arg(bytesDone)
                            .arg(totalLen);
        }
        return false;
    }
    const uint32_t hostCrc =
        calcIeeeCrc32(reinterpret_cast<const uint8_t *>(dataOut.constData()),
                      static_cast<size_t>(dataOut.size()));
    if (hostCrc != devCrc)
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("ISD2360 USB read CRC32 mismatch (host 0x%1 vs dev 0x%2)")
                            .arg(hostCrc, 8, 16, QLatin1Char('0'))
                            .arg(devCrc, 8, 16, QLatin1Char('0'));
        }
        return false;
    }
    return true;
}

bool ProgrammerProtocol::isdWriteStream(UsbBulkTransport &transport, uint8_t flags,
                                        uint16_t byteDelayUs, uint16_t timeoutMs, uint32_t addr,
                                        const QByteArray &data, uint32_t *deviceCrcOut,
                                        const ProgressCb &progress,
                                        const std::atomic_bool *abortFlag, QString *errorOut)
{
    if (data.isEmpty())
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("ISD2360 write payload is empty");
        }
        return false;
    }

    const uint32_t totalLen = static_cast<uint32_t>(data.size());
    const QByteArray req =
        buildIsdWriteStreamReq(0xA0U, 3U, flags, byteDelayUs, timeoutMs, addr, totalLen);
    if (!transport.bulkWrite(req, 2000, nullptr, errorOut))
    {
        return false;
    }

    const uint16_t mps = qMax<uint16_t>(64U, transport.maxPacketSize());
    QByteArray readyPkt;
    if (!transport.bulkRead(readyPkt, qMax<int>(mps, 512), 4000, errorOut))
    {
        return false;
    }

    if (readyPkt.size() == 13 && static_cast<uint8_t>(readyPkt[0]) == kVendorCmdProg &&
        static_cast<uint8_t>(readyPkt[1]) == SubIsdWriteStream &&
        static_cast<uint8_t>(readyPkt[2]) != Ok)
    {
        checkProgReplyHeader(readyPkt, SubIsdWriteStream, 13, errorOut);
        return false;
    }
    if (!checkProgReplyHeader(readyPkt, SubIsdWriteStream, 5, errorOut))
    {
        return false;
    }

    const uint16_t chunkSize = qMax<uint16_t>(64U, readU16Le(readyPkt, 3));
    uint32_t sent = 0U;
    while (sent < totalLen)
    {
        if (isAborted(abortFlag))
        {
            if (errorOut)
            {
                *errorOut = QStringLiteral("ISD2360 write aborted");
            }
            return false;
        }
        const uint32_t n = qMin<uint32_t>(totalLen - sent, chunkSize);
        const QByteArray slice =
            QByteArray::fromRawData(data.constData() + sent, static_cast<qsizetype>(n));
        if (!transport.bulkWrite(slice, 10000, nullptr, errorOut))
        {
            return false;
        }
        sent += n;
        if (progress)
        {
            progress(sent, totalLen);
        }
    }

    QByteArray endPkt;
    if (!transport.bulkRead(endPkt, qMax<int>(mps, 512), 10000, errorOut))
    {
        return false;
    }
    if (!checkProgReplyHeader(endPkt, SubIsdWriteStream, 13, errorOut))
    {
        if (endPkt.size() >= 13 && errorOut)
        {
            *errorOut += QStringLiteral(" (STATUS=0x%1, INT=0x%2, bytes=%3)")
                             .arg(static_cast<uint8_t>(endPkt[11]), 2, 16, QLatin1Char('0'))
                             .arg(static_cast<uint8_t>(endPkt[12]), 2, 16, QLatin1Char('0'))
                             .arg(readU32Le(endPkt, 3));
        }
        return false;
    }

    const uint32_t bytesDone = readU32Le(endPkt, 3);
    const uint32_t devCrc = readU32Le(endPkt, 7);
    if (deviceCrcOut)
    {
        *deviceCrcOut = devCrc;
    }
    if (bytesDone != totalLen)
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("ISD2360 write byte count mismatch (%1 vs %2)")
                            .arg(bytesDone)
                            .arg(totalLen);
        }
        return false;
    }
    const uint32_t hostCrc =
        calcIeeeCrc32(reinterpret_cast<const uint8_t *>(data.constData()),
                      static_cast<size_t>(data.size()));
    if (hostCrc != devCrc)
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("ISD2360 USB write CRC32 mismatch (host 0x%1 vs dev 0x%2)")
                            .arg(hostCrc, 8, 16, QLatin1Char('0'))
                            .arg(devCrc, 8, 16, QLatin1Char('0'));
        }
        return false;
    }
    return true;
}

bool ProgrammerProtocol::isdVerifyCrc32(UsbBulkTransport &transport, uint8_t flags,
                                        uint16_t addrDelayUs, uint16_t timeoutMs, uint32_t addr,
                                        uint32_t totalLen, uint32_t &crcOut,
                                        uint8_t *isdStatusOut, QString *errorOut)
{
    if (totalLen == 0U)
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("totalLen must be > 0");
        }
        return false;
    }
    QByteArray resp;
    const QByteArray req =
        buildIsdCrc32Req(0xA2U, 3U, flags, addrDelayUs, timeoutMs, addr, totalLen);
    if (!transport.transferPacket(req, resp, 30000, errorOut))
    {
        return false;
    }
    if (!checkProgReplyHeader(resp, SubIsdCrc32, 8, errorOut))
    {
        return false;
    }
    crcOut = readU32Le(resp, 3);
    if (isdStatusOut)
    {
        *isdStatusOut = static_cast<uint8_t>(resp[7]);
    }
    return true;
}

} // namespace CherryLink
