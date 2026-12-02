#pragma once

#include "protocol/FirmwareImage.h"

#include <atomic>
#include <cstdint>
#include <functional>
#include <QString>

namespace CherryLink
{
class UsbBulkTransport;

/**
 * @brief 自定义 WinUSB Bootloader 升级协议编解码器（对齐 PROTOCOL.md 第 5 章）
 */
class BootloaderProtocol final
{
public:
    static constexpr uint8_t kCmdSendPageSize = 0x10U;
    static constexpr uint8_t kCmdReqPageSize = 0x11U;
    static constexpr uint8_t kCmdFirmwareDataReply = 0x20U;
    static constexpr uint8_t kCmdFirmwareData = 0x21U;
    static constexpr uint8_t kCmdCrcReply = 0x30U;
    static constexpr uint8_t kCmdAbort = 0x40U;
    static constexpr uint8_t kCmdAbortReply = 0x41U;

    static constexpr uint8_t kFlagAck = (1U << 0);
    static constexpr uint8_t kFlagPageIndexStart = (1U << 1);
    static constexpr uint8_t kFlagPageIndexEnd = (1U << 2);
    static constexpr uint8_t kFlagPageNumEnd = (1U << 3);
    static constexpr uint8_t kFlagPageUnmatched = (1U << 4);
    static constexpr uint8_t kFlagPageIndexUnmatched = (1U << 5);
    static constexpr uint8_t kFlagPageSubMiss = (1U << 6);
    static constexpr uint8_t kFlagCrcUnmatched = (1U << 7);

    static bool requestPageSize(UsbBulkTransport &transport,
                                uint16_t &outPageSize,
                                QString *errorOut = nullptr);

    static bool safeAbort(UsbBulkTransport &transport,
                          bool &outAccepted,
                          QString *errorOut = nullptr);

    static bool flashImage(UsbBulkTransport &transport,
                           const FirmwareImage &image,
                           const std::atomic_bool &cancelRequested,
                           const std::function<void()> &onEraseStarting,
                           const std::function<void(uint32_t currentPage, uint32_t totalPages)> &onProgress,
                           bool *outCancelledBeforeErase = nullptr,
                           QString *errorOut = nullptr);
};

} // namespace CherryLink
