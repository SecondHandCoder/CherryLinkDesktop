#pragma once

#include "transport/UsbDeviceInfo.h"

#include <QByteArray>
#include <QString>
#include <QVector>
#include <cstdint>

struct libusb_context;
struct libusb_device;
struct libusb_device_handle;

namespace CherryLink
{

/**
 * @brief 基于 libusb-1.0 的 CMSIS-DAP v2 / Bootloader Bulk 通信通道
 *        所有方法均设计为在 DeviceManager 专属工作线程中串行调用
 */
class UsbBulkTransport final
{
public:
    UsbBulkTransport();
    ~UsbBulkTransport();

    UsbBulkTransport(const UsbBulkTransport &) = delete;
    UsbBulkTransport &operator=(const UsbBulkTransport &) = delete;

    bool isInitialized() const { return m_ctx != nullptr; }
#ifdef Q_OS_WIN
    bool isOpen() const { return m_handle != nullptr || (m_useWinUsbNative && m_winUsbHandle != nullptr); }
#else
    bool isOpen() const { return m_handle != nullptr; }
#endif

    QVector<UsbDeviceInfo> enumerateDevices();
    bool isDeviceStillPresent(const UsbDeviceInfo &info) const;

    bool open(const UsbDeviceInfo &target, QString *errorOut = nullptr, int *libusbErrOut = nullptr);
    void close();
    bool isHandleAlive();

    bool lastTransferFatal() const { return m_lastTransferFatal; }
    void clearLastTransferFatal() { m_lastTransferFatal = false; }

    const UsbDeviceInfo &openedDeviceInfo() const { return m_openedInfo; }
    uint16_t maxPacketSize() const { return m_openedInfo.maxPacketSize; }

    bool bulkWrite(const QByteArray &data, int timeoutMs, int *transferredOut = nullptr, QString *errorOut = nullptr);
    bool bulkRead(QByteArray &outData, int maxLen, int timeoutMs, QString *errorOut = nullptr);
    void abortAndFlushPipes();
    int drainInPipe(int maxPackets = 16, int packetTimeoutMs = 100);

    /**
     * @brief 标准 CMSIS-DAP / Bootloader 一问一答报文收发（自动吸收满包 ZLP）
     */
    bool transferPacket(const QByteArray &request,
                        QByteArray &response,
                        int timeoutMs = 1500,
                        QString *errorOut = nullptr);

    static void classifyBootloaderFlags(UsbDeviceInfo &info);
    static QString errorString(int libusbErr);
    static bool isFatalWinUsbError(unsigned long winErr);
    static bool isFatalLibusbError(int libusbErr);

private:
    bool inspectDevice(libusb_device *dev, UsbDeviceInfo &outInfo) const;
    static bool matchesDevice(libusb_device *dev, const UsbDeviceInfo &target);

    libusb_context *m_ctx = nullptr;
    libusb_device_handle *m_handle = nullptr;
    UsbDeviceInfo m_openedInfo;
    bool m_interfaceClaimed = false;
    bool m_lastTransferFatal = false;

#ifdef Q_OS_WIN
    void *m_winFileHandle = reinterpret_cast<void *>(-1);
    void *m_winUsbHandle = nullptr;
    int m_winReadTimeoutMs = -1;
    int m_winWriteTimeoutMs = -1;
    bool m_useWinUsbNative = false;
#endif
};

} // namespace CherryLink
