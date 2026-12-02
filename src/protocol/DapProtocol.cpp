#include "protocol/DapProtocol.h"

#include "transport/UsbBulkTransport.h"

#include <QByteArray>

namespace CherryLink
{
namespace
{
inline uint16_t readLe16(const uint8_t *p)
{
    return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
}

inline uint32_t readLe32(const uint8_t *p)
{
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}
} // namespace

bool DapProtocol::queryInfoString(UsbBulkTransport &transport,
                                  InfoId infoId,
                                  QString &outStr,
                                  QString *errorOut)
{
    outStr.clear();
    QByteArray req(2, '\0');
    req[0] = static_cast<char>(kCmdInfo);
    req[1] = static_cast<char>(infoId);

    QByteArray resp;
    if (!transport.transferPacket(req, resp, 1000, errorOut))
    {
        return false;
    }
    if (resp.size() < 2 || static_cast<uint8_t>(resp[0]) != kCmdInfo)
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("Invalid DAP_Info response");
        }
        return false;
    }

    const uint8_t len = static_cast<uint8_t>(resp[1]);
    if (len == 0)
    {
        return true;
    }
    if (resp.size() < 2 + len)
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("Truncated DAP_Info string response");
        }
        return false;
    }

    QByteArray raw = resp.mid(2, len);
    const int nulIdx = raw.indexOf('\0');
    if (nulIdx >= 0)
    {
        raw.truncate(nulIdx);
    }
    outStr = QString::fromUtf8(raw).trimmed();
    return true;
}

bool DapProtocol::queryInfoU16(UsbBulkTransport &transport,
                               InfoId infoId,
                               uint16_t &outVal,
                               QString *errorOut)
{
    outVal = 0;
    QByteArray req(2, '\0');
    req[0] = static_cast<char>(kCmdInfo);
    req[1] = static_cast<char>(infoId);

    QByteArray resp;
    if (!transport.transferPacket(req, resp, 1000, errorOut))
    {
        return false;
    }
    if (resp.size() < 4 || static_cast<uint8_t>(resp[0]) != kCmdInfo ||
        static_cast<uint8_t>(resp[1]) != 2U)
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("Invalid DAP_Info u16 response");
        }
        return false;
    }
    outVal = readLe16(reinterpret_cast<const uint8_t *>(resp.constData() + 2));
    return true;
}

bool DapProtocol::queryInfoU8(UsbBulkTransport &transport,
                              InfoId infoId,
                              uint8_t &outVal,
                              QString *errorOut)
{
    outVal = 0;
    QByteArray req(2, '\0');
    req[0] = static_cast<char>(kCmdInfo);
    req[1] = static_cast<char>(infoId);

    QByteArray resp;
    if (!transport.transferPacket(req, resp, 1000, errorOut))
    {
        return false;
    }
    if (resp.size() < 3 || static_cast<uint8_t>(resp[0]) != kCmdInfo ||
        static_cast<uint8_t>(resp[1]) != 1U)
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("Invalid DAP_Info u8 response");
        }
        return false;
    }
    outVal = static_cast<uint8_t>(resp[2]);
    return true;
}

bool DapProtocol::queryProgInfo(UsbBulkTransport &transport,
                                DeviceIdentity &identity,
                                QString *errorOut)
{
    identity.hasProgSupport = false;
    QByteArray req(2, '\0');
    req[0] = static_cast<char>(kCmdVendor2Prog);
    req[1] = static_cast<char>(ProgGetInfo);

    QByteArray resp;
    if (!transport.transferPacket(req, resp, 1000, errorOut))
    {
        return false;
    }

    if (resp.isEmpty() || static_cast<uint8_t>(resp[0]) == kDapError)
    {
        // Legacy firmware without programmer support; do not treat as fatal transport failure
        return true;
    }

    if (resp.size() < 15 || static_cast<uint8_t>(resp[0]) != kCmdVendor2Prog ||
        static_cast<uint8_t>(resp[1]) != ProgGetInfo || static_cast<uint8_t>(resp[2]) != 0x00U)
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("Unexpected PROG_SUB_GET_INFO response");
        }
        return false;
    }

    const auto *p = reinterpret_cast<const uint8_t *>(resp.constData());
    identity.hasProgSupport = true;
    identity.progProtoMajor = p[3];
    identity.progProtoMinor = p[4];
    identity.progCapMask = readLe32(p + 5);
    identity.progStreamChunkSize = readLe16(p + 9);
    identity.progMaxSpiHz = readLe32(p + 11);
    return true;
}

bool DapProtocol::queryDeviceIdentity(UsbBulkTransport &transport,
                                      DeviceIdentity &identity,
                                      QString *errorOut)
{
    identity = DeviceIdentity {};
    if (!queryInfoString(transport, InfoVendor, identity.vendor, errorOut))
    {
        return false;
    }
    if (!queryInfoString(transport, InfoProduct, identity.product, errorOut))
    {
        return false;
    }
    if (!queryInfoString(transport, InfoSerialNum, identity.serialNumber, errorOut))
    {
        return false;
    }
    if (!queryInfoString(transport, InfoDapFwVer, identity.dapFwVersion, errorOut))
    {
        return false;
    }
    if (!queryInfoString(transport, InfoProductFwVer, identity.productFwVersion, errorOut))
    {
        return false;
    }

    uint16_t pktSize = 0;
    if (queryInfoU16(transport, InfoPacketSize, pktSize, nullptr) && pktSize > 0)
    {
        identity.packetSize = pktSize;
    }
    else
    {
        identity.packetSize = transport.maxPacketSize();
    }

    uint8_t pktCount = 0;
    if (queryInfoU8(transport, InfoPacketCount, pktCount, nullptr) && pktCount > 0)
    {
        identity.packetCount = pktCount;
    }

    QString progErr;
    (void)queryProgInfo(transport, identity, &progErr);
    return true;
}

bool DapProtocol::sendDisconnect(UsbBulkTransport &transport, QString *errorOut)
{
    QByteArray req(1, static_cast<char>(kCmdDisconnect));
    QByteArray resp;
    if (!transport.transferPacket(req, resp, 1000, errorOut))
    {
        return false;
    }
    if (resp.size() < 2 || static_cast<uint8_t>(resp[0]) != kCmdDisconnect ||
        static_cast<uint8_t>(resp[1]) != kDapOk)
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("DAP_Disconnect failed");
        }
        return false;
    }
    return true;
}

bool DapProtocol::enterProgMode(UsbBulkTransport &transport,
                                ProgBusMode busMode,
                                uint8_t flags,
                                uint32_t clkHz,
                                uint32_t *actualClkHz,
                                QString *errorOut)
{
    QByteArray req(8, '\0');
    req[0] = static_cast<char>(kCmdVendor2Prog);
    req[1] = static_cast<char>(ProgEnter);
    req[2] = static_cast<char>(busMode);
    req[3] = static_cast<char>(flags);
    req[4] = static_cast<char>(clkHz & 0xFFU);
    req[5] = static_cast<char>((clkHz >> 8) & 0xFFU);
    req[6] = static_cast<char>((clkHz >> 16) & 0xFFU);
    req[7] = static_cast<char>((clkHz >> 24) & 0xFFU);

    QByteArray resp;
    if (!transport.transferPacket(req, resp, 1500, errorOut))
    {
        return false;
    }
    if (resp.size() < 8 || static_cast<uint8_t>(resp[0]) != kCmdVendor2Prog ||
        static_cast<uint8_t>(resp[1]) != ProgEnter)
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("Invalid PROG_SUB_ENTER response");
        }
        return false;
    }

    const uint8_t status = static_cast<uint8_t>(resp[2]);
    if (status != 0x00U)
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("PROG_SUB_ENTER rejected with status 0x%1")
                            .arg(status, 2, 16, QLatin1Char('0'));
        }
        return false;
    }
    if (actualClkHz)
    {
        *actualClkHz = readLe32(reinterpret_cast<const uint8_t *>(resp.constData() + 4));
    }
    return true;
}

bool DapProtocol::exitProgMode(UsbBulkTransport &transport, QString *errorOut)
{
    QByteArray req(2, '\0');
    req[0] = static_cast<char>(kCmdVendor2Prog);
    req[1] = static_cast<char>(ProgExit);

    QByteArray resp;
    if (!transport.transferPacket(req, resp, 1000, errorOut))
    {
        return false;
    }
    if (resp.size() < 3 || static_cast<uint8_t>(resp[0]) != kCmdVendor2Prog ||
        static_cast<uint8_t>(resp[1]) != ProgExit || static_cast<uint8_t>(resp[2]) != 0x00U)
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("PROG_SUB_EXIT failed");
        }
        return false;
    }
    return true;
}

bool DapProtocol::enterBootloader(UsbBulkTransport &transport, QString *errorOut)
{
    // Step 1: ID_DAP_Vendor0 (0x80) + 0x1257 LE
    QByteArray unlockReq(3, '\0');
    unlockReq[0] = static_cast<char>(kCmdVendor0BootUnlock);
    unlockReq[1] = static_cast<char>(kBootMagic & 0xFFU);
    unlockReq[2] = static_cast<char>((kBootMagic >> 8) & 0xFFU);

    QByteArray unlockResp;
    if (!transport.transferPacket(unlockReq, unlockResp, 1000, errorOut))
    {
        return false;
    }
    if (unlockResp.size() < 2 || static_cast<uint8_t>(unlockResp[0]) != kCmdVendor0BootUnlock ||
        static_cast<uint8_t>(unlockResp[1]) != kDapOk)
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("Device rejected bootloader unlock magic (0x80)");
        }
        return false;
    }

    // Step 2: ID_DAP_Vendor1 (0x81) — MCU immediately performs NVIC_SystemReset() without IN reply
    QByteArray resetReq(1, static_cast<char>(kCmdVendor1BootReset));
    QString writeErr;
    (void)transport.bulkWrite(resetReq, 500, nullptr, &writeErr);
    return true;
}

} // namespace CherryLink
