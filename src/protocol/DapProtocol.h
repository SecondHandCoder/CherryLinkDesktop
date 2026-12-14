#pragma once

#include "transport/UsbDeviceInfo.h"

#include <QString>
#include <cstdint>

namespace CherryLink
{
class UsbBulkTransport;

/**
 * @brief 标准 CMSIS-DAP 与 Vendor (0x80/0x81/0x82) 协议编解码器
 */
class DapProtocol final
{
public:
    static constexpr uint8_t kCmdInfo = 0x00U;
    static constexpr uint8_t kCmdDisconnect = 0x03U;
    static constexpr uint8_t kCmdTransferAbort = 0x07U;
    static constexpr uint8_t kCmdVendor0BootUnlock = 0x80U;
    static constexpr uint8_t kCmdVendor1BootReset = 0x81U;
    static constexpr uint8_t kCmdVendor2Prog = 0x82U;

    static constexpr uint16_t kBootMagic = 0x1257U;

    static constexpr uint8_t kDapOk = 0x00U;
    static constexpr uint8_t kDapError = 0xFFU;

    enum InfoId : uint8_t
    {
        InfoVendor = 0x01U,
        InfoProduct = 0x02U,
        InfoSerialNum = 0x03U,
        InfoDapFwVer = 0x04U,
        InfoProductFwVer = 0x09U,
        InfoCapabilities = 0xF0U,
        InfoTimestampClock = 0xF1U,
        InfoPacketCount = 0xFEU,
        InfoPacketSize = 0xFFU
    };

    enum ProgSubCmd : uint8_t
    {
        ProgGetInfo = 0x00U,
        ProgEnter = 0x01U,
        ProgExit = 0x02U,
        ProgSetPin = 0x03U
    };

    enum ProgBusMode : uint8_t
    {
        ProgBusNone = 0U,
        ProgBusSpi = 1U,
        ProgBusI2c = 2U,
        ProgBusMw = 3U,
        ProgBusIsd2360 = 3U
    };

    static bool queryInfoString(UsbBulkTransport &transport,
                                InfoId infoId,
                                QString &outStr,
                                QString *errorOut = nullptr);
    static bool queryInfoU16(UsbBulkTransport &transport,
                             InfoId infoId,
                             uint16_t &outVal,
                             QString *errorOut = nullptr);
    static bool queryInfoU8(UsbBulkTransport &transport,
                            InfoId infoId,
                            uint8_t &outVal,
                            QString *errorOut = nullptr);
    static bool queryProgInfo(UsbBulkTransport &transport,
                              DeviceIdentity &identity,
                              QString *errorOut = nullptr);
    static bool queryDeviceIdentity(UsbBulkTransport &transport,
                                    DeviceIdentity &identity,
                                    QString *errorOut = nullptr);

    static bool sendDisconnect(UsbBulkTransport &transport, QString *errorOut = nullptr);
    static bool enterProgMode(UsbBulkTransport &transport,
                              ProgBusMode busMode,
                              uint8_t flags,
                              uint32_t clkHz,
                              uint32_t *actualClkHz = nullptr,
                              QString *errorOut = nullptr);
    static bool exitProgMode(UsbBulkTransport &transport, QString *errorOut = nullptr);
    static bool enterBootloader(UsbBulkTransport &transport, QString *errorOut = nullptr);
};

} // namespace CherryLink
