#include "protocol/BootloaderProtocol.h"

#include "core/HardwareTypes.h"
#include "transport/UsbBulkTransport.h"

#include <QByteArray>
#include <cstring>

namespace CherryLink
{
namespace
{
struct BootHeader
{
    uint8_t type = 0;
    uint8_t request = 0;
    uint16_t value = 0;
    uint16_t index = 0;
    uint16_t length = 0;
};

QByteArray encodePacket(const BootHeader &hdr, const char *payload = nullptr, int payloadLen = 0)
{
    QByteArray pkt(8 + payloadLen, '\0');
    pkt[0] = static_cast<char>(hdr.type);
    pkt[1] = static_cast<char>(hdr.request);
    pkt[2] = static_cast<char>(hdr.value & 0xFFU);
    pkt[3] = static_cast<char>((hdr.value >> 8) & 0xFFU);
    pkt[4] = static_cast<char>(hdr.index & 0xFFU);
    pkt[5] = static_cast<char>((hdr.index >> 8) & 0xFFU);
    pkt[6] = static_cast<char>(hdr.length & 0xFFU);
    pkt[7] = static_cast<char>((hdr.length >> 8) & 0xFFU);
    if (payload && payloadLen > 0)
    {
        std::memcpy(pkt.data() + 8, payload, static_cast<size_t>(payloadLen));
    }
    return pkt;
}

bool decodeHeader(const QByteArray &pkt, BootHeader &hdr)
{
    if (pkt.size() < 8)
    {
        return false;
    }
    const auto *p = reinterpret_cast<const uint8_t *>(pkt.constData());
    hdr.type = p[0];
    hdr.request = p[1];
    hdr.value = static_cast<uint16_t>(p[2]) | (static_cast<uint16_t>(p[3]) << 8);
    hdr.index = static_cast<uint16_t>(p[4]) | (static_cast<uint16_t>(p[5]) << 8);
    hdr.length = static_cast<uint16_t>(p[6]) | (static_cast<uint16_t>(p[7]) << 8);
    return true;
}

bool sendPage(UsbBulkTransport &transport,
              uint16_t pageIndex,
              const char *pageData,
              uint16_t pageSize,
              uint16_t maxPacketSize,
              QString *errorOut)
{
    const uint16_t maxPayload = (maxPacketSize > 8U) ? static_cast<uint16_t>(maxPacketSize - 8U) : 56U;
    uint16_t offset = 0;
    uint16_t subIndex = 0;

    while (offset < pageSize)
    {
        const uint16_t chunk = qMin<uint16_t>(maxPayload, static_cast<uint16_t>(pageSize - offset));
        uint8_t flags = 0;
        if (offset == 0)
        {
            flags |= BootloaderProtocol::kFlagPageIndexStart;
        }
        if (offset + chunk >= pageSize)
        {
            flags |= BootloaderProtocol::kFlagPageIndexEnd;
        }

        BootHeader hdr;
        hdr.type = BootloaderProtocol::kCmdFirmwareData;
        hdr.request = flags;
        hdr.value = pageIndex;
        hdr.index = subIndex;
        hdr.length = chunk;

        const QByteArray req = encodePacket(hdr, pageData + offset, chunk);
        QByteArray resp;
        if (!transport.transferPacket(req, resp, 2500, errorOut))
        {
            return false;
        }

        BootHeader replyHdr;
        if (!decodeHeader(resp, replyHdr) ||
            replyHdr.type != BootloaderProtocol::kCmdFirmwareDataReply)
        {
            if (errorOut)
            {
                *errorOut = QStringLiteral("Invalid Bootloader data reply header (page %1)").arg(pageIndex);
            }
            return false;
        }

        if ((replyHdr.request & BootloaderProtocol::kFlagAck) == 0U ||
            (replyHdr.request & (BootloaderProtocol::kFlagPageUnmatched |
                                 BootloaderProtocol::kFlagPageIndexUnmatched |
                                 BootloaderProtocol::kFlagPageSubMiss)) != 0U)
        {
            if (errorOut)
            {
                *errorOut = QStringLiteral("Bootloader NACK at page %1 sub %2 (flags=0x%3)")
                                .arg(pageIndex)
                                .arg(subIndex)
                                .arg(replyHdr.request, 2, 16, QLatin1Char('0'));
            }
            return false;
        }

        offset = static_cast<uint16_t>(offset + chunk);
        ++subIndex;
    }

    return true;
}
} // namespace

bool BootloaderProtocol::requestPageSize(UsbBulkTransport &transport,
                                         uint16_t &outPageSize,
                                         QString *errorOut)
{
    outPageSize = 0;
    BootHeader reqHdr;
    reqHdr.type = kCmdReqPageSize;

    QByteArray resp;
    if (!transport.transferPacket(encodePacket(reqHdr), resp, 1500, errorOut))
    {
        return false;
    }

    BootHeader respHdr;
    if (!decodeHeader(resp, respHdr) || respHdr.type != kCmdSendPageSize)
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("Invalid Bootloader page size handshake reply");
        }
        return false;
    }
    outPageSize = respHdr.value;
    return outPageSize > 0;
}

bool BootloaderProtocol::safeAbort(UsbBulkTransport &transport, bool &outAccepted, QString *errorOut)
{
    outAccepted = false;
    BootHeader reqHdr;
    reqHdr.type = kCmdAbort;

    QByteArray resp;
    if (!transport.transferPacket(encodePacket(reqHdr), resp, 1500, errorOut))
    {
        return false;
    }

    BootHeader respHdr;
    if (!decodeHeader(resp, respHdr) || respHdr.type != kCmdAbortReply)
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("Invalid Bootloader abort reply");
        }
        return false;
    }

    outAccepted = (respHdr.request & kFlagAck) != 0U;
    return true;
}

bool BootloaderProtocol::flashImage(
    UsbBulkTransport &transport,
    const FirmwareImage &image,
    const std::atomic_bool &cancelRequested,
    const std::function<void()> &onEraseStarting,
    const std::function<void(uint32_t currentPage, uint32_t totalPages)> &onProgress,
    bool *outCancelledBeforeErase,
    QString *errorOut)
{
    if (outCancelledBeforeErase)
    {
        *outCancelledBeforeErase = false;
    }
    if (!image.isValid())
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("Invalid firmware image");
        }
        return false;
    }

    if (cancelRequested.load())
    {
        if (outCancelledBeforeErase)
        {
            *outCancelledBeforeErase = true;
        }
        if (errorOut)
        {
            *errorOut = QStringLiteral("Cancelled before Flash erase");
        }
        return false;
    }

    uint16_t pageSize = 0;
    if (!requestPageSize(transport, pageSize, errorOut))
    {
        return false;
    }
    if (pageSize != ProtocolConstants::kFlashPageSize)
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("Unsupported Bootloader flash page size: %1").arg(pageSize);
        }
        return false;
    }

    if (cancelRequested.load())
    {
        if (outCancelledBeforeErase)
        {
            *outCancelledBeforeErase = true;
        }
        if (errorOut)
        {
            *errorOut = QStringLiteral("Cancelled before Flash erase");
        }
        return false;
    }

    if (onEraseStarting)
    {
        onEraseStarting();
    }

    const uint16_t mps = qMax<uint16_t>(64U, transport.maxPacketSize());
    const uint32_t totalPages = image.totalPages;
    const char *raw = image.paddedAppBytes.constData();

    for (uint32_t page = 0; page < totalPages; ++page)
    {
        bool ok = false;
        QString pageErr;
        for (int attempt = 0; attempt < 3; ++attempt)
        {
            if (sendPage(transport,
                         static_cast<uint16_t>(page),
                         raw + (page * pageSize),
                         pageSize,
                         mps,
                         &pageErr))
            {
                ok = true;
                break;
            }
        }
        if (!ok)
        {
            if (errorOut)
            {
                *errorOut = pageErr;
            }
            return false;
        }

        if (onProgress)
        {
            onProgress(page + 1U, totalPages);
        }
    }

    // Final stage: send whole-image hardware CRC-32 for verification & auto-reset
    BootHeader crcReq;
    crcReq.type = kCmdFirmwareData;
    crcReq.request = kFlagPageNumEnd;
    crcReq.value = static_cast<uint16_t>(totalPages);
    crcReq.index = 0;
    crcReq.length = 4;

    uint8_t crcBytes[4] = {
        static_cast<uint8_t>(image.hardwareCrc32 & 0xFFU),
        static_cast<uint8_t>((image.hardwareCrc32 >> 8) & 0xFFU),
        static_cast<uint8_t>((image.hardwareCrc32 >> 16) & 0xFFU),
        static_cast<uint8_t>((image.hardwareCrc32 >> 24) & 0xFFU),
    };

    QByteArray crcResp;
    if (!transport.transferPacket(
            encodePacket(crcReq, reinterpret_cast<const char *>(crcBytes), 4),
            crcResp,
            3000,
            errorOut))
    {
        return false;
    }

    BootHeader crcReply;
    if (!decodeHeader(crcResp, crcReply) || crcReply.type != kCmdCrcReply)
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("Invalid Bootloader CRC reply header");
        }
        return false;
    }

    if ((crcReply.request & kFlagCrcUnmatched) != 0U)
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("Firmware hardware CRC-32 verification failed on device");
        }
        return false;
    }

    return true;
}

} // namespace CherryLink
