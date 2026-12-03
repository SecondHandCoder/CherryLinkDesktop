#pragma once

#include "core/HardwareTypes.h"

#include <QMetaType>
#include <QString>
#include <QVector>
#include <cstdint>

namespace CherryLink
{

/**
 * @brief USB 总线上枚举到的 CherryLink 设备信息（App 或 Bootloader 模式）
 */
struct UsbDeviceInfo
{
    uint16_t vid = 0;
    uint16_t pid = 0;
    uint16_t bcdDevice = 0;
    uint8_t busNumber = 0;
    uint8_t deviceAddress = 0;
    QVector<uint8_t> portPath;

    QString manufacturer;
    QString product;
    QString serialNumber;

    uint8_t numInterfaces = 0;
    uint16_t maxPacketSize = 512;

    bool isBootloader = false;
    bool isLegacyBoard = false;
    bool permissionDenied = false;
    int lastLibusbError = 0;

    QString winDevicePath;
    QString diagnosticDetail;

    bool isValid() const { return vid == ProtocolConstants::kUsbVid && pid == ProtocolConstants::kUsbPid; }

    QString topologyKey() const
    {
        if (!winDevicePath.isEmpty() && busNumber == 0 && portPath.isEmpty())
        {
            return winDevicePath.toLower();
        }
        QString key = QStringLiteral("bus%1:").arg(busNumber);
        if (portPath.isEmpty())
        {
            key += QStringLiteral("addr%1").arg(deviceAddress);
            return key;
        }
        for (int i = 0; i < portPath.size(); ++i)
        {
            if (i > 0)
            {
                key += QLatin1Char('.');
            }
            key += QString::number(portPath.at(i));
        }
        return key;
    }

    QString uniqueKey() const
    {
        if (!serialNumber.isEmpty() && !isLegacyBoard)
        {
            return serialNumber;
        }
        return topologyKey();
    }
};

/**
 * @brief 通过 CMSIS-DAP ID_DAP_Info (0x00) 与 PROG_SUB_GET_INFO (0x82 0x00) 查得的设备元数据
 */
struct DeviceIdentity
{
    QString vendor;
    QString product;
    QString serialNumber;
    QString dapFwVersion;
    QString productFwVersion; // 格式 vYYYYMMDD；旧固件为空串
    uint16_t packetSize = 512;
    uint8_t packetCount = 2;

    bool hasProgSupport = false;
    uint8_t progProtoMajor = 0;
    uint8_t progProtoMinor = 0;
    uint32_t progCapMask = 0;
    uint16_t progStreamChunkSize = 2048;
    uint32_t progMaxSpiHz = 18000000;
};

} // namespace CherryLink

Q_DECLARE_METATYPE(CherryLink::UsbDeviceInfo)
Q_DECLARE_METATYPE(CherryLink::DeviceIdentity)
