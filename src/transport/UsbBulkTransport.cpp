#include "transport/UsbBulkTransport.h"

#include <libusb.h>
#include <cstring>

namespace CherryLink
{
namespace
{
QString readUsbString(libusb_device_handle *handle, uint8_t idx)
{
    if (!handle || idx == 0)
    {
        return {};
    }
    unsigned char buf[256] = {0};
    const int len = libusb_get_string_descriptor_ascii(handle, idx, buf, sizeof(buf) - 1);
    if (len <= 0)
    {
        return {};
    }
    return QString::fromUtf8(reinterpret_cast<const char *>(buf), len).trimmed();
}

void detectBootloaderFlags(UsbDeviceInfo &info)
{
    const bool byProduct = info.product.contains(QStringLiteral("Boot"), Qt::CaseInsensitive);
    const bool byBcd = (info.bcdDevice == ProtocolConstants::kBcdDeviceBoot);
    const bool byIntfCount = (info.numInterfaces == 1);
    info.isBootloader = byProduct || byBcd || byIntfCount;
    info.isLegacyBoard = (info.serialNumber == QLatin1String(ProtocolConstants::kLegacySerialNumber));
}
} // namespace

UsbBulkTransport::UsbBulkTransport()
{
    if (libusb_init(&m_ctx) != LIBUSB_SUCCESS)
    {
        m_ctx = nullptr;
    }
}

UsbBulkTransport::~UsbBulkTransport()
{
    close();
    if (m_ctx)
    {
        libusb_exit(m_ctx);
        m_ctx = nullptr;
    }
}

QVector<UsbDeviceInfo> UsbBulkTransport::enumerateDevices()
{
    QVector<UsbDeviceInfo> result;
    if (!m_ctx)
    {
        return result;
    }

    libusb_device **list = nullptr;
    const ssize_t count = libusb_get_device_list(m_ctx, &list);
    if (count < 0 || !list)
    {
        return result;
    }

    for (ssize_t i = 0; i < count; ++i)
    {
        libusb_device *dev = list[i];
        libusb_device_descriptor desc {};
        if (libusb_get_device_descriptor(dev, &desc) != LIBUSB_SUCCESS)
        {
            continue;
        }
        if (desc.idVendor != ProtocolConstants::kUsbVid ||
            desc.idProduct != ProtocolConstants::kUsbPid)
        {
            continue;
        }

        UsbDeviceInfo info;
        if (inspectDevice(dev, info))
        {
            result.append(info);
        }
    }

    libusb_free_device_list(list, 1);
    return result;
}

bool UsbBulkTransport::inspectDevice(libusb_device *dev, UsbDeviceInfo &outInfo) const
{
    libusb_device_descriptor desc {};
    if (libusb_get_device_descriptor(dev, &desc) != LIBUSB_SUCCESS)
    {
        return false;
    }

    outInfo.vid = desc.idVendor;
    outInfo.pid = desc.idProduct;
    outInfo.bcdDevice = desc.bcdDevice;
    outInfo.busNumber = libusb_get_bus_number(dev);
    outInfo.deviceAddress = libusb_get_device_address(dev);

    uint8_t ports[8] = {0};
    const int portCount = libusb_get_port_numbers(dev, ports, sizeof(ports));
    outInfo.portPath.clear();
    for (int i = 0; i < portCount; ++i)
    {
        outInfo.portPath.append(ports[i]);
    }

    // Parse Interface 0 endpoints & interface count
    libusb_config_descriptor *cfg = nullptr;
    if (libusb_get_active_config_descriptor(dev, &cfg) != LIBUSB_SUCCESS)
    {
        if (libusb_get_config_descriptor(dev, 0, &cfg) != LIBUSB_SUCCESS)
        {
            cfg = nullptr;
        }
    }
    if (cfg)
    {
        outInfo.numInterfaces = cfg->bNumInterfaces;
        if (cfg->bNumInterfaces > 0 && cfg->interface[0].num_altsetting > 0)
        {
            const libusb_interface_descriptor &alt = cfg->interface[0].altsetting[0];
            for (uint8_t e = 0; e < alt.bNumEndpoints; ++e)
            {
                const uint8_t addr = alt.endpoint[e].bEndpointAddress;
                if (addr == ProtocolConstants::kDapOutEndpoint ||
                    addr == ProtocolConstants::kDapInEndpoint)
                {
                    outInfo.maxPacketSize = alt.endpoint[e].wMaxPacketSize;
                    break;
                }
            }
        }
        libusb_free_config_descriptor(cfg);
    }

    if (outInfo.maxPacketSize == 0)
    {
        const int speed = libusb_get_device_speed(dev);
        outInfo.maxPacketSize = (speed >= LIBUSB_SPEED_HIGH) ? 512 : 64;
    }

    // If this device is already open by us, reuse cached strings without re-opening
    if (m_handle && m_openedInfo.busNumber == outInfo.busNumber &&
        m_openedInfo.deviceAddress == outInfo.deviceAddress)
    {
        outInfo.manufacturer = m_openedInfo.manufacturer;
        outInfo.product = m_openedInfo.product;
        outInfo.serialNumber = m_openedInfo.serialNumber;
        detectBootloaderFlags(outInfo);
        return true;
    }

    libusb_device_handle *tmpHandle = nullptr;
    const int rc = libusb_open(dev, &tmpHandle);
    if (rc == LIBUSB_SUCCESS && tmpHandle)
    {
        outInfo.manufacturer = readUsbString(tmpHandle, desc.iManufacturer);
        outInfo.product = readUsbString(tmpHandle, desc.iProduct);
        outInfo.serialNumber = readUsbString(tmpHandle, desc.iSerialNumber);
        libusb_close(tmpHandle);
    }
    else
    {
        outInfo.lastLibusbError = rc;
        if (rc == LIBUSB_ERROR_ACCESS || rc == LIBUSB_ERROR_NOT_SUPPORTED)
        {
            outInfo.permissionDenied = true;
        }
    }

    detectBootloaderFlags(outInfo);
    return true;
}

bool UsbBulkTransport::matchesDevice(libusb_device *dev, const UsbDeviceInfo &target)
{
    libusb_device_descriptor desc {};
    if (libusb_get_device_descriptor(dev, &desc) != LIBUSB_SUCCESS)
    {
        return false;
    }
    if (desc.idVendor != target.vid || desc.idProduct != target.pid)
    {
        return false;
    }
    return libusb_get_bus_number(dev) == target.busNumber &&
           libusb_get_device_address(dev) == target.deviceAddress;
}

bool UsbBulkTransport::isDeviceStillPresent(const UsbDeviceInfo &info) const
{
    if (!m_ctx || !info.isValid())
    {
        return false;
    }

    libusb_device **list = nullptr;
    const ssize_t count = libusb_get_device_list(m_ctx, &list);
    if (count < 0 || !list)
    {
        return false;
    }

    bool found = false;
    for (ssize_t i = 0; i < count; ++i)
    {
        if (matchesDevice(list[i], info))
        {
            found = true;
            break;
        }
    }
    libusb_free_device_list(list, 1);
    return found;
}

bool UsbBulkTransport::open(const UsbDeviceInfo &target, QString *errorOut, int *libusbErrOut)
{
    close();
    if (!m_ctx)
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("libusb context not initialized");
        }
        return false;
    }

    libusb_device **list = nullptr;
    const ssize_t count = libusb_get_device_list(m_ctx, &list);
    if (count < 0 || !list)
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("Failed to list USB devices");
        }
        return false;
    }

    libusb_device *matchedDev = nullptr;
    for (ssize_t i = 0; i < count; ++i)
    {
        if (matchesDevice(list[i], target))
        {
            matchedDev = list[i];
            break;
        }
    }

    if (!matchedDev)
    {
        libusb_free_device_list(list, 1);
        if (errorOut)
        {
            *errorOut = QStringLiteral("Target USB device disappeared before open");
        }
        if (libusbErrOut)
        {
            *libusbErrOut = LIBUSB_ERROR_NO_DEVICE;
        }
        return false;
    }

    int rc = libusb_open(matchedDev, &m_handle);
    if (rc != LIBUSB_SUCCESS || !m_handle)
    {
        libusb_free_device_list(list, 1);
        m_handle = nullptr;
        if (libusbErrOut)
        {
            *libusbErrOut = rc;
        }
        if (errorOut)
        {
            *errorOut = errorString(rc);
        }
        return false;
    }

    // Refresh strings once opened
    m_openedInfo = target;
    libusb_device_descriptor desc {};
    if (libusb_get_device_descriptor(matchedDev, &desc) == LIBUSB_SUCCESS)
    {
        if (m_openedInfo.manufacturer.isEmpty())
        {
            m_openedInfo.manufacturer = readUsbString(m_handle, desc.iManufacturer);
        }
        if (m_openedInfo.product.isEmpty())
        {
            m_openedInfo.product = readUsbString(m_handle, desc.iProduct);
        }
        if (m_openedInfo.serialNumber.isEmpty())
        {
            m_openedInfo.serialNumber = readUsbString(m_handle, desc.iSerialNumber);
        }
        detectBootloaderFlags(m_openedInfo);
    }

    libusb_free_device_list(list, 1);

    // Best-effort auto-detach kernel driver (relevant on Linux; harmless no-op on Windows)
    libusb_set_auto_detach_kernel_driver(m_handle, 1);

    rc = libusb_claim_interface(m_handle, ProtocolConstants::kDapInterfaceNumber);
    if (rc != LIBUSB_SUCCESS)
    {
        if (libusbErrOut)
        {
            *libusbErrOut = rc;
        }
        if (errorOut)
        {
            *errorOut = errorString(rc);
        }
        libusb_close(m_handle);
        m_handle = nullptr;
        m_openedInfo = UsbDeviceInfo {};
        return false;
    }

    m_interfaceClaimed = true;
    return true;
}

void UsbBulkTransport::close()
{
    if (m_handle)
    {
        if (m_interfaceClaimed)
        {
            libusb_release_interface(m_handle, ProtocolConstants::kDapInterfaceNumber);
            m_interfaceClaimed = false;
        }
        libusb_close(m_handle);
        m_handle = nullptr;
    }
    m_openedInfo = UsbDeviceInfo {};
}

bool UsbBulkTransport::bulkWrite(const QByteArray &data,
                                 int timeoutMs,
                                 int *transferredOut,
                                 QString *errorOut)
{
    if (!m_handle)
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("USB device is not open");
        }
        return false;
    }

    int actual = 0;
    const int rc = libusb_bulk_transfer(
        m_handle,
        ProtocolConstants::kDapOutEndpoint,
        reinterpret_cast<unsigned char *>(const_cast<char *>(data.constData())),
        data.size(),
        &actual,
        static_cast<unsigned int>(timeoutMs));
    if (transferredOut)
    {
        *transferredOut = actual;
    }
    if (rc != LIBUSB_SUCCESS)
    {
        if (errorOut)
        {
            *errorOut = errorString(rc);
        }
        return false;
    }
    if (actual != data.size())
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("Short bulk write (%1 / %2 bytes)").arg(actual).arg(data.size());
        }
        return false;
    }
    return true;
}

bool UsbBulkTransport::bulkRead(QByteArray &outData, int maxLen, int timeoutMs, QString *errorOut)
{
    if (!m_handle)
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("USB device is not open");
        }
        return false;
    }

    outData.resize(maxLen);
    int actual = 0;
    const int rc = libusb_bulk_transfer(
        m_handle,
        ProtocolConstants::kDapInEndpoint,
        reinterpret_cast<unsigned char *>(outData.data()),
        maxLen,
        &actual,
        static_cast<unsigned int>(timeoutMs));
    if (rc != LIBUSB_SUCCESS)
    {
        outData.clear();
        if (errorOut)
        {
            *errorOut = errorString(rc);
        }
        return false;
    }
    outData.resize(actual);
    return true;
}

bool UsbBulkTransport::transferPacket(const QByteArray &request,
                                      QByteArray &response,
                                      int timeoutMs,
                                      QString *errorOut)
{
    if (!bulkWrite(request, timeoutMs, nullptr, errorOut))
    {
        return false;
    }

    const int mps = qMax(64, static_cast<int>(m_openedInfo.maxPacketSize));
    if (!bulkRead(response, mps, timeoutMs, errorOut))
    {
        return false;
    }

    // Firmware sends a trailing ZLP whenever IN transfer length is an exact multiple of MPS
    if (!response.isEmpty() && (response.size() % mps) == 0)
    {
        QByteArray zlpBuf;
        QString dummyErr;
        (void)bulkRead(zlpBuf, mps, 20, &dummyErr);
    }
    return true;
}

QString UsbBulkTransport::errorString(int libusbErr)
{
    return QString::fromUtf8(libusb_strerror(static_cast<libusb_error>(libusbErr)));
}

} // namespace CherryLink
