#include "transport/UsbBulkTransport.h"

#include <libusb.h>
#include <cstring>

#ifdef Q_OS_WIN
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <setupapi.h>
#include <cfgmgr32.h>
#include <winusb.h>
#include <QSet>
#include <QStringList>
#endif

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

#ifdef Q_OS_WIN

const GUID kGuidCmsisDapV2 = {
    0xCDB3B5AD, 0x293B, 0x4663, {0xAA, 0x36, 0x1A, 0xAE, 0x46, 0x46, 0x37, 0x76}};
const GUID kGuidDevInterfaceUsbDevice = {
    0xA5DCBF10, 0x6530, 0x11D2, {0x90, 0x1F, 0x00, 0xC0, 0x4F, 0xB9, 0x51, 0xED}};

QString formatWinError(DWORD errCode)
{
    wchar_t *msgBuf = nullptr;
    const DWORD flags =
        FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS;
    const DWORD chars = FormatMessageW(
        flags, nullptr, errCode, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
        reinterpret_cast<LPWSTR>(&msgBuf), 0, nullptr);
    QString text;
    if (chars > 0 && msgBuf)
    {
        text = QString::fromWCharArray(msgBuf, static_cast<int>(chars)).trimmed();
        LocalFree(msgBuf);
    }
    return text.isEmpty()
               ? QStringLiteral("WinError %1").arg(errCode)
               : QStringLiteral("%1 (WinError %2)").arg(text).arg(errCode);
}

class WinUsbApi final
{
public:
    using FnInitialize = BOOL(WINAPI *)(HANDLE, PWINUSB_INTERFACE_HANDLE);
    using FnFree = BOOL(WINAPI *)(WINUSB_INTERFACE_HANDLE);
    using FnGetDescriptor =
        BOOL(WINAPI *)(WINUSB_INTERFACE_HANDLE, UCHAR, UCHAR, USHORT, PUCHAR, ULONG, PULONG);
    using FnQueryInterfaceSettings =
        BOOL(WINAPI *)(WINUSB_INTERFACE_HANDLE, UCHAR, PUSB_INTERFACE_DESCRIPTOR);
    using FnQueryPipe =
        BOOL(WINAPI *)(WINUSB_INTERFACE_HANDLE, UCHAR, UCHAR, PWINUSB_PIPE_INFORMATION);
    using FnSetPipePolicy =
        BOOL(WINAPI *)(WINUSB_INTERFACE_HANDLE, UCHAR, ULONG, ULONG, PVOID);
    using FnReadPipe =
        BOOL(WINAPI *)(WINUSB_INTERFACE_HANDLE, UCHAR, PUCHAR, ULONG, PULONG, LPOVERLAPPED);
    using FnWritePipe =
        BOOL(WINAPI *)(WINUSB_INTERFACE_HANDLE, UCHAR, PUCHAR, ULONG, PULONG, LPOVERLAPPED);
    using FnAbortPipe = BOOL(WINAPI *)(WINUSB_INTERFACE_HANDLE, UCHAR);
    using FnFlushPipe = BOOL(WINAPI *)(WINUSB_INTERFACE_HANDLE, UCHAR);

    static WinUsbApi &instance()
    {
        static WinUsbApi inst;
        return inst;
    }

    bool isAvailable() const { return m_ready; }
    QString loadError() const { return m_loadError; }

    FnInitialize initialize = nullptr;
    FnFree free = nullptr;
    FnGetDescriptor getDescriptor = nullptr;
    FnQueryInterfaceSettings queryInterfaceSettings = nullptr;
    FnQueryPipe queryPipe = nullptr;
    FnSetPipePolicy setPipePolicy = nullptr;
    FnReadPipe readPipe = nullptr;
    FnWritePipe writePipe = nullptr;
    FnAbortPipe abortPipe = nullptr;
    FnFlushPipe flushPipe = nullptr;

private:
    template <typename Fn>
    static Fn loadProc(HMODULE mod, const char *name)
    {
        return reinterpret_cast<Fn>(reinterpret_cast<void (*)()>(GetProcAddress(mod, name)));
    }

    WinUsbApi()
    {
        m_mod = LoadLibraryW(L"winusb.dll");
        if (!m_mod)
        {
            m_loadError = formatWinError(GetLastError());
            return;
        }
        initialize = loadProc<FnInitialize>(m_mod, "WinUsb_Initialize");
        free = loadProc<FnFree>(m_mod, "WinUsb_Free");
        getDescriptor = loadProc<FnGetDescriptor>(m_mod, "WinUsb_GetDescriptor");
        queryInterfaceSettings =
            loadProc<FnQueryInterfaceSettings>(m_mod, "WinUsb_QueryInterfaceSettings");
        queryPipe = loadProc<FnQueryPipe>(m_mod, "WinUsb_QueryPipe");
        setPipePolicy = loadProc<FnSetPipePolicy>(m_mod, "WinUsb_SetPipePolicy");
        readPipe = loadProc<FnReadPipe>(m_mod, "WinUsb_ReadPipe");
        writePipe = loadProc<FnWritePipe>(m_mod, "WinUsb_WritePipe");
        abortPipe = loadProc<FnAbortPipe>(m_mod, "WinUsb_AbortPipe");
        flushPipe = loadProc<FnFlushPipe>(m_mod, "WinUsb_FlushPipe");

        m_ready = initialize && free && getDescriptor && queryInterfaceSettings && queryPipe &&
                  setPipePolicy && readPipe && writePipe;
        if (!m_ready)
        {
            m_loadError = QStringLiteral("winusb.dll is missing required exports");
        }
    }

    HMODULE m_mod = nullptr;
    bool m_ready = false;
    QString m_loadError;
};

bool parseGuidString(const QString &raw, GUID &outGuid)
{
    QString s = raw.trimmed();
    if (s.startsWith(QLatin1Char('{')))
    {
        s.remove(0, 1);
    }
    if (s.endsWith(QLatin1Char('}')))
    {
        s.chop(1);
    }
    const QStringList parts = s.split(QLatin1Char('-'));
    if (parts.size() != 5 || parts[0].size() != 8 || parts[1].size() != 4 ||
        parts[2].size() != 4 || parts[3].size() != 4 || parts[4].size() != 12)
    {
        return false;
    }

    bool ok0 = false;
    bool ok1 = false;
    bool ok2 = false;
    bool ok3 = false;
    const quint32 d1 = parts[0].toUInt(&ok0, 16);
    const quint16 d2 = parts[1].toUShort(&ok1, 16);
    const quint16 d3 = parts[2].toUShort(&ok2, 16);
    const quint16 d4Hi = parts[3].toUShort(&ok3, 16);
    if (!ok0 || !ok1 || !ok2 || !ok3)
    {
        return false;
    }

    outGuid.Data1 = d1;
    outGuid.Data2 = d2;
    outGuid.Data3 = d3;
    outGuid.Data4[0] = static_cast<unsigned char>((d4Hi >> 8) & 0xFF);
    outGuid.Data4[1] = static_cast<unsigned char>(d4Hi & 0xFF);
    for (int i = 0; i < 6; ++i)
    {
        bool okByte = false;
        const quint16 b = parts[4].mid(i * 2, 2).toUShort(&okByte, 16);
        if (!okByte)
        {
            return false;
        }
        outGuid.Data4[2 + i] = static_cast<unsigned char>(b & 0xFF);
    }
    return true;
}

QString guidToString(const GUID &g)
{
    return QStringLiteral("{%1-%2-%3-%4%5-%6%7%8%9%10%11}")
        .arg(static_cast<quint32>(g.Data1), 8, 16, QLatin1Char('0'))
        .arg(static_cast<quint16>(g.Data2), 4, 16, QLatin1Char('0'))
        .arg(static_cast<quint16>(g.Data3), 4, 16, QLatin1Char('0'))
        .arg(g.Data4[0], 2, 16, QLatin1Char('0'))
        .arg(g.Data4[1], 2, 16, QLatin1Char('0'))
        .arg(g.Data4[2], 2, 16, QLatin1Char('0'))
        .arg(g.Data4[3], 2, 16, QLatin1Char('0'))
        .arg(g.Data4[4], 2, 16, QLatin1Char('0'))
        .arg(g.Data4[5], 2, 16, QLatin1Char('0'))
        .arg(g.Data4[6], 2, 16, QLatin1Char('0'))
        .arg(g.Data4[7], 2, 16, QLatin1Char('0'))
        .toUpper();
}

QString readDevRegString(HDEVINFO devInfo, SP_DEVINFO_DATA &devData, DWORD prop)
{
    DWORD regType = 0;
    DWORD needed = 0;
    SetupDiGetDeviceRegistryPropertyW(devInfo, &devData, prop, &regType, nullptr, 0, &needed);
    if (needed == 0 || needed > 8192)
    {
        return {};
    }
    QByteArray buf(static_cast<int>(needed + 4), '\0');
    if (!SetupDiGetDeviceRegistryPropertyW(devInfo, &devData, prop, &regType,
                                           reinterpret_cast<PBYTE>(buf.data()), needed, nullptr))
    {
        return {};
    }
    return QString::fromWCharArray(reinterpret_cast<const wchar_t *>(buf.constData())).trimmed();
}

QStringList readDevRegMultiSz(HDEVINFO devInfo, SP_DEVINFO_DATA &devData, DWORD prop)
{
    DWORD regType = 0;
    DWORD needed = 0;
    SetupDiGetDeviceRegistryPropertyW(devInfo, &devData, prop, &regType, nullptr, 0, &needed);
    if (needed == 0 || needed > 16384)
    {
        return {};
    }
    QByteArray buf(static_cast<int>(needed + 4), '\0');
    if (!SetupDiGetDeviceRegistryPropertyW(devInfo, &devData, prop, &regType,
                                           reinterpret_cast<PBYTE>(buf.data()), needed, nullptr))
    {
        return {};
    }
    QStringList out;
    const wchar_t *p = reinterpret_cast<const wchar_t *>(buf.constData());
    const wchar_t *end = reinterpret_cast<const wchar_t *>(buf.constData() + needed);
    while (p < end && *p != L'\0')
    {
        const QString s = QString::fromWCharArray(p).trimmed();
        if (!s.isEmpty())
        {
            out.append(s);
        }
        p += wcslen(p) + 1;
    }
    return out;
}

bool readDevRegDword(HDEVINFO devInfo, SP_DEVINFO_DATA &devData, DWORD prop, DWORD &valOut)
{
    DWORD regType = 0;
    DWORD val = 0;
    DWORD needed = sizeof(val);
    if (!SetupDiGetDeviceRegistryPropertyW(devInfo, &devData, prop, &regType,
                                           reinterpret_cast<PBYTE>(&val), sizeof(val), &needed))
    {
        return false;
    }
    valOut = val;
    return true;
}

QList<GUID> readDeviceInterfaceGuids(HDEVINFO devInfo, SP_DEVINFO_DATA &devData)
{
    QList<GUID> guids;
    QSet<QString> seen;
    auto appendGuid = [&](const GUID &g) {
        const QString k = guidToString(g);
        if (!seen.contains(k))
        {
            seen.insert(k);
            guids.append(g);
        }
    };

    HKEY hKey =
        SetupDiOpenDevRegKey(devInfo, &devData, DICS_FLAG_GLOBAL, 0, DIREG_DEV, KEY_QUERY_VALUE);
    if (hKey != INVALID_HANDLE_VALUE)
    {
        auto readKeyValue = [&](const wchar_t *valName) {
            DWORD type = 0;
            DWORD bytes = 0;
            if (RegQueryValueExW(hKey, valName, nullptr, &type, nullptr, &bytes) != ERROR_SUCCESS ||
                bytes == 0 || bytes > 16384)
            {
                return;
            }
            QByteArray raw(static_cast<int>(bytes + 4), '\0');
            if (RegQueryValueExW(hKey, valName, nullptr, &type,
                                 reinterpret_cast<LPBYTE>(raw.data()), &bytes) != ERROR_SUCCESS)
            {
                return;
            }
            if (type == REG_MULTI_SZ)
            {
                const wchar_t *p = reinterpret_cast<const wchar_t *>(raw.constData());
                const wchar_t *end = reinterpret_cast<const wchar_t *>(raw.constData() + bytes);
                while (p < end && *p != L'\0')
                {
                    GUID g {};
                    if (parseGuidString(QString::fromWCharArray(p), g))
                    {
                        appendGuid(g);
                    }
                    p += wcslen(p) + 1;
                }
            }
            else if (type == REG_SZ)
            {
                GUID g {};
                if (parseGuidString(
                        QString::fromWCharArray(reinterpret_cast<const wchar_t *>(raw.constData())),
                        g))
                {
                    appendGuid(g);
                }
            }
        };

        readKeyValue(L"DeviceInterfaceGUIDs");
        readKeyValue(L"DeviceInterfaceGUID");
        RegCloseKey(hKey);
    }

    appendGuid(kGuidCmsisDapV2);
    return guids;
}

QString findInterfacePathForDevInst(DEVINST targetInst,
                                    const QString &targetInstId,
                                    const QList<GUID> &guids)
{
    for (const GUID &guid : guids)
    {
        HDEVINFO ifaceInfo = SetupDiGetClassDevsW(
            &guid, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
        if (ifaceInfo == INVALID_HANDLE_VALUE)
        {
            continue;
        }

        SP_DEVICE_INTERFACE_DATA ifaceData {};
        ifaceData.cbSize = sizeof(SP_DEVICE_INTERFACE_DATA);
        for (DWORD idx = 0; SetupDiEnumDeviceInterfaces(ifaceInfo, nullptr, &guid, idx, &ifaceData);
             ++idx)
        {
            DWORD reqSize = 0;
            SetupDiGetDeviceInterfaceDetailW(
                ifaceInfo, &ifaceData, nullptr, 0, &reqSize, nullptr);
            if (reqSize < sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W) || reqSize > 32768)
            {
                continue;
            }
            QByteArray buf(static_cast<int>(reqSize), '\0');
            auto *detail = reinterpret_cast<PSP_DEVICE_INTERFACE_DETAIL_DATA_W>(buf.data());
            detail->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);

            SP_DEVINFO_DATA devData {};
            devData.cbSize = sizeof(SP_DEVINFO_DATA);
            if (SetupDiGetDeviceInterfaceDetailW(
                    ifaceInfo, &ifaceData, detail, reqSize, nullptr, &devData))
            {
                bool sameInst = (devData.DevInst == targetInst);
                if (!sameInst && !targetInstId.isEmpty())
                {
                    wchar_t idBuf[512] = {0};
                    if (CM_Get_Device_IDW(devData.DevInst, idBuf, 512, 0) == CR_SUCCESS)
                    {
                        sameInst = (QString::fromWCharArray(idBuf).compare(
                                        targetInstId, Qt::CaseInsensitive) == 0);
                    }
                }
                if (sameInst)
                {
                    const QString path = QString::fromWCharArray(detail->DevicePath);
                    SetupDiDestroyDeviceInfoList(ifaceInfo);
                    return path;
                }
            }
        }
        SetupDiDestroyDeviceInfoList(ifaceInfo);
    }
    return {};
}

bool matchesCherryLinkVidPid(const QString &instId, const QStringList &hwIds)
{
    const QString vidPidNeedle = QStringLiteral("VID_1A86&PID_0204");
    if (instId.contains(vidPidNeedle, Qt::CaseInsensitive))
    {
        return true;
    }
    for (const QString &hw : hwIds)
    {
        if (hw.contains(vidPidNeedle, Qt::CaseInsensitive))
        {
            return true;
        }
    }
    return false;
}

bool isWinUsbInterfacePathPresent(const QString &devicePath)
{
    if (devicePath.isEmpty())
    {
        return false;
    }

    HDEVINFO devInfo = SetupDiGetClassDevsW(
        nullptr, nullptr, nullptr, DIGCF_PRESENT | DIGCF_ALLCLASSES);
    if (devInfo == INVALID_HANDLE_VALUE)
    {
        return false;
    }

    SP_DEVINFO_DATA devData {};
    devData.cbSize = sizeof(SP_DEVINFO_DATA);

    for (DWORD i = 0; SetupDiEnumDeviceInfo(devInfo, i, &devData); ++i)
    {
        wchar_t idBuf[512] = {0};
        if (CM_Get_Device_IDW(devData.DevInst, idBuf, 512, 0) != CR_SUCCESS)
        {
            continue;
        }
        const QString instId = QString::fromWCharArray(idBuf);
        if (!instId.contains(QStringLiteral("VID_1A86&PID_0204"), Qt::CaseInsensitive))
        {
            const QStringList hwIds = readDevRegMultiSz(devInfo, devData, SPDRP_HARDWAREID);
            if (!matchesCherryLinkVidPid(instId, hwIds))
            {
                continue;
            }
        }
        QList<GUID> guids = readDeviceInterfaceGuids(devInfo, devData);
        guids.append(kGuidDevInterfaceUsbDevice);
        const QString foundPath = findInterfacePathForDevInst(devData.DevInst, instId, guids);
        if (!foundPath.isEmpty() && foundPath.compare(devicePath, Qt::CaseInsensitive) == 0)
        {
            SetupDiDestroyDeviceInfoList(devInfo);
            return true;
        }
    }

    SetupDiDestroyDeviceInfoList(devInfo);
    return false;
}

uint16_t extractRevisionFromHardwareIds(const QStringList &hwIds)
{
    for (const QString &id : hwIds)
    {
        const int idx = id.indexOf(QStringLiteral("REV_"), 0, Qt::CaseInsensitive);
        if (idx >= 0 && idx + 8 <= id.size())
        {
            bool ok = false;
            const uint val = id.mid(idx + 4, 4).toUInt(&ok, 16);
            if (ok)
            {
                return static_cast<uint16_t>(val);
            }
        }
    }
    return 0;
}

QString extractSerialFromDevInst(DEVINST devInst, const QString &instId)
{
    auto tailSerial = [](const QString &id) -> QString {
        const int sep = id.lastIndexOf(QLatin1Char('\\'));
        if (sep < 0 || sep + 1 >= id.size())
        {
            return {};
        }
        const QString tail = id.mid(sep + 1).trimmed();
        // Windows generates '&'-delimited instance IDs when no serial exists or on MI_xx children
        if (tail.isEmpty() || tail.contains(QLatin1Char('&')))
        {
            return {};
        }
        return tail;
    };

    const QString direct = tailSerial(instId);
    if (!direct.isEmpty())
    {
        return direct;
    }

    DEVINST parentInst = 0;
    if (CM_Get_Parent(&parentInst, devInst, 0) == CR_SUCCESS)
    {
        wchar_t parentBuf[512] = {0};
        if (CM_Get_Device_IDW(parentInst, parentBuf, 512, 0) == CR_SUCCESS)
        {
            return tailSerial(QString::fromWCharArray(parentBuf));
        }
    }
    return {};
}

QString readWinUsbStringDesc(WINUSB_INTERFACE_HANDLE iface, uint8_t index, uint16_t langId)
{
    if (!iface || index == 0)
    {
        return {};
    }
    auto &api = WinUsbApi::instance();
    if (!api.isAvailable())
    {
        return {};
    }

    unsigned char buf[256] = {0};
    ULONG len = 0;
    if (!api.getDescriptor(iface, USB_STRING_DESCRIPTOR_TYPE, index, langId, buf, sizeof(buf),
                           &len) ||
        len < 2)
    {
        return {};
    }
    const int descBytes = qMin<int>(static_cast<int>(len), static_cast<int>(buf[0]));
    if (descBytes <= 2)
    {
        return {};
    }
    const int wcharCount = (descBytes - 2) / 2;
    return QString::fromUtf16(reinterpret_cast<const char16_t *>(buf + 2), wcharCount).trimmed();
}

void enumerateWinUsbDevices(QVector<UsbDeviceInfo> &readyOut, QVector<UsbDeviceInfo> &blockedOut)
{
    readyOut.clear();
    blockedOut.clear();

    HDEVINFO devInfo = SetupDiGetClassDevsW(
        nullptr, nullptr, nullptr, DIGCF_PRESENT | DIGCF_ALLCLASSES);
    if (devInfo == INVALID_HANDLE_VALUE)
    {
        return;
    }

    const bool winUsbLoaded = WinUsbApi::instance().isAvailable();
    const QString winUsbErr = WinUsbApi::instance().loadError();

    SP_DEVINFO_DATA devData {};
    devData.cbSize = sizeof(SP_DEVINFO_DATA);

    for (DWORD i = 0; SetupDiEnumDeviceInfo(devInfo, i, &devData); ++i)
    {
        wchar_t idBuf[512] = {0};
        if (CM_Get_Device_IDW(devData.DevInst, idBuf, 512, 0) != CR_SUCCESS)
        {
            continue;
        }
        const QString instId = QString::fromWCharArray(idBuf);
        QStringList hwIds;
        if (!instId.contains(QStringLiteral("VID_1A86&PID_0204"), Qt::CaseInsensitive))
        {
            hwIds = readDevRegMultiSz(devInfo, devData, SPDRP_HARDWAREID);
            if (!matchesCherryLinkVidPid(instId, hwIds))
            {
                continue;
            }
        }

        const QString service = readDevRegString(devInfo, devData, SPDRP_SERVICE);
        const bool hasMi = instId.contains(QStringLiteral("&MI_"), Qt::CaseInsensitive);
        const bool isMi00 = instId.contains(QStringLiteral("&MI_00"), Qt::CaseInsensitive);

        if (hasMi && !isMi00)
        {
            continue;
        }
        if (!hasMi && service.compare(QStringLiteral("usbccgp"), Qt::CaseInsensitive) == 0)
        {
            continue;
        }

        UsbDeviceInfo info;
        info.vid = ProtocolConstants::kUsbVid;
        info.pid = ProtocolConstants::kUsbPid;

        DWORD busNum = 0;
        if (readDevRegDword(devInfo, devData, SPDRP_BUSNUMBER, busNum))
        {
            info.busNumber = static_cast<uint8_t>(busNum & 0xFFU);
        }
        DWORD devAddr = 0;
        if (readDevRegDword(devInfo, devData, SPDRP_ADDRESS, devAddr))
        {
            info.deviceAddress = static_cast<uint8_t>(devAddr & 0xFFU);
        }

        if (hwIds.isEmpty())
        {
            hwIds = readDevRegMultiSz(devInfo, devData, SPDRP_HARDWAREID);
        }
        info.bcdDevice = extractRevisionFromHardwareIds(hwIds);
        info.product = readDevRegString(devInfo, devData, SPDRP_FRIENDLYNAME);
        if (info.product.isEmpty())
        {
            info.product = readDevRegString(devInfo, devData, SPDRP_DEVICEDESC);
        }
        info.serialNumber = extractSerialFromDevInst(devData.DevInst, instId);

        QList<GUID> candidateGuids = readDeviceInterfaceGuids(devInfo, devData);
        candidateGuids.append(kGuidDevInterfaceUsbDevice);
        info.winDevicePath = findInterfacePathForDevInst(devData.DevInst, instId, candidateGuids);
        UsbBulkTransport::classifyBootloaderFlags(info);

        if (winUsbLoaded &&
            service.compare(QStringLiteral("WinUSB"), Qt::CaseInsensitive) == 0 &&
            !info.winDevicePath.isEmpty())
        {
            readyOut.append(info);
        }
        else
        {
            info.permissionDenied = true;
            if (!winUsbLoaded)
            {
                info.diagnosticDetail =
                    QStringLiteral("winusb.dll load failed (%1); driver service='%2', dev='%3'")
                        .arg(winUsbErr,
                             service.isEmpty() ? QStringLiteral("none") : service,
                             instId);
            }
            else if (service.compare(QStringLiteral("WinUSB"), Qt::CaseInsensitive) != 0)
            {
                info.diagnosticDetail = QStringLiteral("driver service is '%1' (expected WinUSB) for '%2'")
                                            .arg(service.isEmpty() ? QStringLiteral("none") : service,
                                                 instId);
            }
            else
            {
                info.diagnosticDetail = QStringLiteral(
                    "WinUSB device '%1' has no active DeviceInterfaceGUID path").arg(instId);
            }
            blockedOut.append(info);
        }
    }

    SetupDiDestroyDeviceInfoList(devInfo);
}

#endif // Q_OS_WIN

} // namespace

void UsbBulkTransport::classifyBootloaderFlags(UsbDeviceInfo &info)
{
    const bool isCompositeMi00 =
        info.winDevicePath.contains(QStringLiteral("mi_00"), Qt::CaseInsensitive);
    const bool byProduct = info.product.contains(QStringLiteral("Boot"), Qt::CaseInsensitive);
    const bool byBcd = (info.bcdDevice == ProtocolConstants::kBcdDeviceBoot);
    const bool byIntfCount = (!isCompositeMi00 && info.numInterfaces == 1);
    info.isBootloader = byProduct || byBcd || byIntfCount;
    info.isLegacyBoard =
        (info.serialNumber == QLatin1String(ProtocolConstants::kLegacySerialNumber));
}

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
#ifdef Q_OS_WIN
    QVector<UsbDeviceInfo> nativeReady;
    QVector<UsbDeviceInfo> nativeBlocked;
    enumerateWinUsbDevices(nativeReady, nativeBlocked);
    if (!nativeReady.isEmpty())
    {
        return nativeReady;
    }
#endif

    QVector<UsbDeviceInfo> result;
    if (m_ctx)
    {
        libusb_device **list = nullptr;
        const ssize_t count = libusb_get_device_list(m_ctx, &list);
        if (count >= 0 && list)
        {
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
#ifdef Q_OS_WIN
                    if (info.winDevicePath.isEmpty() && !nativeBlocked.isEmpty())
                    {
                        for (const UsbDeviceInfo &nb : nativeBlocked)
                        {
                            if (!nb.diagnosticDetail.isEmpty())
                            {
                                info.diagnosticDetail = nb.diagnosticDetail;
                                break;
                            }
                        }
                    }
#endif
                    result.append(info);
                }
            }
            libusb_free_device_list(list, 1);
        }
    }

#ifdef Q_OS_WIN
    if (result.isEmpty() && !nativeBlocked.isEmpty())
    {
        return nativeBlocked;
    }
#endif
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
        classifyBootloaderFlags(outInfo);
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

    classifyBootloaderFlags(outInfo);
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
    if (!info.isValid())
    {
        return false;
    }

#ifdef Q_OS_WIN
    if (m_useWinUsbNative && !info.winDevicePath.isEmpty())
    {
        return isWinUsbInterfacePathPresent(info.winDevicePath);
    }
#endif

    if (!m_ctx)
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

#ifdef Q_OS_WIN
    QString winErr;
    if (!target.winDevicePath.isEmpty())
    {
        auto &api = WinUsbApi::instance();
        if (api.isAvailable())
        {
            const std::wstring wPath = target.winDevicePath.toStdWString();
            HANDLE hFile = CreateFileW(wPath.c_str(),
                                       GENERIC_READ | GENERIC_WRITE,
                                       FILE_SHARE_READ | FILE_SHARE_WRITE,
                                       nullptr,
                                       OPEN_EXISTING,
                                       FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OVERLAPPED,
                                       nullptr);
            if (hFile == INVALID_HANDLE_VALUE)
            {
                winErr = QStringLiteral("CreateFileW failed: %1").arg(formatWinError(GetLastError()));
            }
            else
            {
                WINUSB_INTERFACE_HANDLE hWinUsb = nullptr;
                if (!api.initialize(hFile, &hWinUsb) || !hWinUsb)
                {
                    winErr = QStringLiteral("WinUsb_Initialize failed: %1")
                                 .arg(formatWinError(GetLastError()));
                    CloseHandle(hFile);
                }
                else
                {
                    m_winFileHandle = static_cast<void *>(hFile);
                    m_winUsbHandle = static_cast<void *>(hWinUsb);
                    m_winReadTimeoutMs = -1;
                    m_winWriteTimeoutMs = -1;
                    m_useWinUsbNative = true;
                    m_interfaceClaimed = true;

                    m_openedInfo = target;

                    // Configure bulk pipe policies (auto clear stall, disable auto ZLP termination)
                    UCHAR autoClear = 1;
                    UCHAR shortTerm = 0;
                    (void)api.setPipePolicy(
                        hWinUsb, ProtocolConstants::kDapOutEndpoint, AUTO_CLEAR_STALL,
                        sizeof(autoClear), &autoClear);
                    (void)api.setPipePolicy(
                        hWinUsb, ProtocolConstants::kDapOutEndpoint, SHORT_PACKET_TERMINATE,
                        sizeof(shortTerm), &shortTerm);
                    (void)api.setPipePolicy(
                        hWinUsb, ProtocolConstants::kDapInEndpoint, AUTO_CLEAR_STALL,
                        sizeof(autoClear), &autoClear);

                    // Inspect WinUSB interface pipes for exact MPS
                    USB_INTERFACE_DESCRIPTOR ifDesc {};
                    if (api.queryInterfaceSettings(hWinUsb, 0, &ifDesc))
                    {
                        for (UCHAR p = 0; p < ifDesc.bNumEndpoints; ++p)
                        {
                            WINUSB_PIPE_INFORMATION pipeInfo {};
                            if (api.queryPipe(hWinUsb, 0, p, &pipeInfo) &&
                                (pipeInfo.PipeId == ProtocolConstants::kDapOutEndpoint ||
                                 pipeInfo.PipeId == ProtocolConstants::kDapInEndpoint) &&
                                pipeInfo.MaximumPacketSize > 0)
                            {
                                m_openedInfo.maxPacketSize = pipeInfo.MaximumPacketSize;
                                break;
                            }
                        }
                    }

                    // Query USB device & configuration descriptors for bcdDevice, numInterfaces & strings
                    const bool isCompositeChild =
                        target.winDevicePath.contains(QStringLiteral("mi_00"), Qt::CaseInsensitive);
                    USB_CONFIGURATION_DESCRIPTOR cfgDesc {};
                    ULONG descLen = 0;
                    if (api.getDescriptor(hWinUsb, USB_CONFIGURATION_DESCRIPTOR_TYPE, 0, 0,
                                          reinterpret_cast<PUCHAR>(&cfgDesc), sizeof(cfgDesc),
                                          &descLen) &&
                        descLen >= sizeof(USB_CONFIGURATION_DESCRIPTOR))
                    {
                        // usbccgp.sys synthesizes a 1-interface config descriptor for MI_00 children
                        if (!isCompositeChild || cfgDesc.bNumInterfaces > 1)
                        {
                            m_openedInfo.numInterfaces = cfgDesc.bNumInterfaces;
                        }
                    }

                    USB_DEVICE_DESCRIPTOR devDesc {};
                    if (api.getDescriptor(hWinUsb, USB_DEVICE_DESCRIPTOR_TYPE, 0, 0,
                                          reinterpret_cast<PUCHAR>(&devDesc), sizeof(devDesc),
                                          &descLen) &&
                        descLen >= sizeof(USB_DEVICE_DESCRIPTOR))
                    {
                        m_openedInfo.bcdDevice = devDesc.bcdDevice;
                        uint16_t langId = 0x0409U;
                        unsigned char langBuf[64] = {0};
                        ULONG langLen = 0;
                        if (api.getDescriptor(hWinUsb, USB_STRING_DESCRIPTOR_TYPE, 0, 0, langBuf,
                                              sizeof(langBuf), &langLen) &&
                            langLen >= 4)
                        {
                            langId = static_cast<uint16_t>(langBuf[2]) |
                                     (static_cast<uint16_t>(langBuf[3]) << 8);
                        }

                        const QString mfg =
                            readWinUsbStringDesc(hWinUsb, devDesc.iManufacturer, langId);
                        if (!mfg.isEmpty())
                        {
                            m_openedInfo.manufacturer = mfg;
                        }
                        const QString prod =
                            readWinUsbStringDesc(hWinUsb, devDesc.iProduct, langId);
                        if (!prod.isEmpty())
                        {
                            m_openedInfo.product = prod;
                        }
                        const QString ser =
                            readWinUsbStringDesc(hWinUsb, devDesc.iSerialNumber, langId);
                        if (!ser.isEmpty())
                        {
                            m_openedInfo.serialNumber = ser;
                        }
                    }

                    classifyBootloaderFlags(m_openedInfo);
                    m_lastTransferFatal = false;
                    return true;
                }
            }
        }
        else
        {
            winErr = QStringLiteral("winusb.dll load failed: %1").arg(api.loadError());
        }

        // Only try libusb fallback if we have valid bus/address metadata from libusb
        if (target.busNumber == 0 && target.deviceAddress == 0)
        {
            if (errorOut)
            {
                *errorOut = winErr;
            }
            if (libusbErrOut)
            {
                *libusbErrOut = LIBUSB_ERROR_ACCESS;
            }
            return false;
        }
    }
#endif

    if (!m_ctx)
    {
        if (errorOut)
        {
#ifdef Q_OS_WIN
            *errorOut = !winErr.isEmpty() ? winErr : QStringLiteral("libusb context not initialized");
#else
            *errorOut = QStringLiteral("libusb context not initialized");
#endif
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
#ifdef Q_OS_WIN
            *errorOut = !winErr.isEmpty() ? winErr
                                          : QStringLiteral("Target USB device disappeared before open");
#else
            *errorOut = QStringLiteral("Target USB device disappeared before open");
#endif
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
#ifdef Q_OS_WIN
            *errorOut = !winErr.isEmpty()
                            ? QStringLiteral("%1; libusb: %2").arg(winErr, errorString(rc))
                            : errorString(rc);
#else
            *errorOut = errorString(rc);
#endif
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
        classifyBootloaderFlags(m_openedInfo);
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
    m_lastTransferFatal = false;
    return true;
}

void UsbBulkTransport::close()
{
#ifdef Q_OS_WIN
    if (m_useWinUsbNative)
    {
        auto &api = WinUsbApi::instance();
        if (m_winUsbHandle && api.isAvailable())
        {
            (void)api.free(static_cast<WINUSB_INTERFACE_HANDLE>(m_winUsbHandle));
        }
        m_winUsbHandle = nullptr;
        HANDLE hFile = static_cast<HANDLE>(m_winFileHandle);
        if (hFile != INVALID_HANDLE_VALUE && hFile != nullptr)
        {
            CloseHandle(hFile);
        }
        m_winFileHandle = reinterpret_cast<void *>(INVALID_HANDLE_VALUE);
        m_winReadTimeoutMs = -1;
        m_winWriteTimeoutMs = -1;
        m_useWinUsbNative = false;
        m_interfaceClaimed = false;
    }
#endif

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
    m_lastTransferFatal = false;
}

bool UsbBulkTransport::isHandleAlive()
{
    if (!isOpen())
    {
        return false;
    }

#ifdef Q_OS_WIN
    if (m_useWinUsbNative)
    {
        auto &api = WinUsbApi::instance();
        auto hWinUsb = static_cast<WINUSB_INTERFACE_HANDLE>(m_winUsbHandle);
        if (!hWinUsb || !api.isAvailable())
        {
            m_lastTransferFatal = true;
            return false;
        }

        USB_DEVICE_DESCRIPTOR devDesc {};
        ULONG descLen = 0;
        if (api.getDescriptor(hWinUsb, USB_DEVICE_DESCRIPTOR_TYPE, 0, 0,
                              reinterpret_cast<PUCHAR>(&devDesc), sizeof(devDesc), &descLen) &&
            descLen >= sizeof(USB_DEVICE_DESCRIPTOR))
        {
            return true;
        }

        const DWORD err = GetLastError();
        if (isFatalWinUsbError(static_cast<unsigned long>(err)))
        {
            m_lastTransferFatal = true;
            return false;
        }
        return true;
    }
#endif

    if (!m_handle)
    {
        return false;
    }

    unsigned char statusBuf[2] = {0, 0};
    const int rc = libusb_control_transfer(
        m_handle,
        static_cast<uint8_t>(LIBUSB_ENDPOINT_IN | LIBUSB_REQUEST_TYPE_STANDARD |
                             LIBUSB_RECIPIENT_DEVICE),
        static_cast<uint8_t>(LIBUSB_REQUEST_GET_STATUS),
        0,
        0,
        statusBuf,
        sizeof(statusBuf),
        200);
    if (rc < 0 && isFatalLibusbError(rc))
    {
        m_lastTransferFatal = true;
        return false;
    }
    return true;
}

bool UsbBulkTransport::bulkWrite(const QByteArray &data,
                                 int timeoutMs,
                                 int *transferredOut,
                                 QString *errorOut)
{
    m_lastTransferFatal = false;
#ifdef Q_OS_WIN
    if (m_useWinUsbNative)
    {
        auto &api = WinUsbApi::instance();
        auto hWinUsb = static_cast<WINUSB_INTERFACE_HANDLE>(m_winUsbHandle);
        if (!hWinUsb || !api.isAvailable())
        {
            m_lastTransferFatal = true;
            if (errorOut)
            {
                *errorOut = QStringLiteral("WinUSB device is not open");
            }
            return false;
        }

        const int clampedTimeout = qMax(1, timeoutMs);
        if (m_winWriteTimeoutMs != clampedTimeout)
        {
            ULONG tv = static_cast<ULONG>(clampedTimeout);
            (void)api.setPipePolicy(hWinUsb, ProtocolConstants::kDapOutEndpoint,
                                    PIPE_TRANSFER_TIMEOUT, sizeof(tv), &tv);
            m_winWriteTimeoutMs = clampedTimeout;
        }

        ULONG actual = 0;
        const BOOL ok = api.writePipe(
            hWinUsb,
            ProtocolConstants::kDapOutEndpoint,
            reinterpret_cast<PUCHAR>(const_cast<char *>(data.constData())),
            static_cast<ULONG>(data.size()),
            &actual,
            nullptr);
        if (transferredOut)
        {
            *transferredOut = static_cast<int>(actual);
        }
        if (!ok)
        {
            const DWORD err = GetLastError();
            m_lastTransferFatal = isFatalWinUsbError(static_cast<unsigned long>(err));
            if (errorOut)
            {
                *errorOut = formatWinError(err);
            }
            return false;
        }
        if (static_cast<int>(actual) != data.size())
        {
            if (errorOut)
            {
                *errorOut = QStringLiteral("Short bulk write (%1 / %2 bytes)")
                                .arg(actual)
                                .arg(data.size());
            }
            return false;
        }
        return true;
    }
#endif

    if (!m_handle)
    {
        m_lastTransferFatal = true;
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
        m_lastTransferFatal = isFatalLibusbError(rc);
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
    m_lastTransferFatal = false;
#ifdef Q_OS_WIN
    if (m_useWinUsbNative)
    {
        auto &api = WinUsbApi::instance();
        auto hWinUsb = static_cast<WINUSB_INTERFACE_HANDLE>(m_winUsbHandle);
        if (!hWinUsb || !api.isAvailable())
        {
            m_lastTransferFatal = true;
            if (errorOut)
            {
                *errorOut = QStringLiteral("WinUSB device is not open");
            }
            return false;
        }

        const int clampedTimeout = qMax(1, timeoutMs);
        if (m_winReadTimeoutMs != clampedTimeout)
        {
            ULONG tv = static_cast<ULONG>(clampedTimeout);
            (void)api.setPipePolicy(hWinUsb, ProtocolConstants::kDapInEndpoint,
                                    PIPE_TRANSFER_TIMEOUT, sizeof(tv), &tv);
            m_winReadTimeoutMs = clampedTimeout;
        }

        outData.resize(maxLen);
        ULONG actual = 0;
        const BOOL ok = api.readPipe(
            hWinUsb,
            ProtocolConstants::kDapInEndpoint,
            reinterpret_cast<PUCHAR>(outData.data()),
            static_cast<ULONG>(maxLen),
            &actual,
            nullptr);
        if (!ok)
        {
            const DWORD err = GetLastError();
            m_lastTransferFatal = isFatalWinUsbError(static_cast<unsigned long>(err));
            outData.clear();
            if (errorOut)
            {
                *errorOut = formatWinError(err);
            }
            return false;
        }
        outData.resize(static_cast<int>(actual));
        return true;
    }
#endif

    if (!m_handle)
    {
        m_lastTransferFatal = true;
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
        m_lastTransferFatal = isFatalLibusbError(rc);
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

void UsbBulkTransport::abortAndFlushPipes()
{
#ifdef Q_OS_WIN
    if (m_useWinUsbNative)
    {
        auto &api = WinUsbApi::instance();
        auto hWinUsb = static_cast<WINUSB_INTERFACE_HANDLE>(m_winUsbHandle);
        if (hWinUsb && api.isAvailable())
        {
            if (api.abortPipe)
            {
                (void)api.abortPipe(hWinUsb, ProtocolConstants::kDapInEndpoint);
                (void)api.abortPipe(hWinUsb, ProtocolConstants::kDapOutEndpoint);
            }
            if (api.flushPipe)
            {
                (void)api.flushPipe(hWinUsb, ProtocolConstants::kDapInEndpoint);
            }
        }
    }
#endif
}

int UsbBulkTransport::drainInPipe(int maxPackets, int packetTimeoutMs)
{
    if (!isOpen() || maxPackets <= 0)
    {
        return 0;
    }
    const int pktLen = qMax(64, static_cast<int>(m_openedInfo.maxPacketSize));
    const int timeout = qMax(1, packetTimeoutMs);
    int drained = 0;
    QByteArray discard;
    for (int i = 0; i < maxPackets; ++i)
    {
        if (!bulkRead(discard, pktLen, timeout, nullptr))
        {
            break;
        }
        ++drained;
    }
    return drained;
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

bool UsbBulkTransport::isFatalWinUsbError(unsigned long winErr)
{
    switch (winErr)
    {
    case 2UL:    // ERROR_FILE_NOT_FOUND
    case 6UL:    // ERROR_INVALID_HANDLE
    case 21UL:   // ERROR_NOT_READY
    case 22UL:   // ERROR_BAD_COMMAND ("设备不识别此命令。")
    case 31UL:   // ERROR_GEN_FAILURE
    case 55UL:   // ERROR_DEV_NOT_EXIST
    case 1167UL: // ERROR_DEVICE_NOT_CONNECTED
        return true;
    default:
        return false;
    }
}

bool UsbBulkTransport::isFatalLibusbError(int libusbErr)
{
    switch (libusbErr)
    {
    case LIBUSB_ERROR_IO:
    case LIBUSB_ERROR_NO_DEVICE:
    case LIBUSB_ERROR_NOT_FOUND:
    case LIBUSB_ERROR_PIPE:
        return true;
    default:
        return false;
    }
}

} // namespace CherryLink
