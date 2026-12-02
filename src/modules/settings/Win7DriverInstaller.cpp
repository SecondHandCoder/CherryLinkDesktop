#include "modules/settings/Win7DriverInstaller.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QOperatingSystemVersion>
#include <QStandardPaths>
#include <QSysInfo>
#include <QTextStream>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#endif

namespace CherryLink
{
namespace
{

constexpr const char *kDapInfName = "cherrylink_dap_winusb.inf";
constexpr const char *kCdcInfName = "cherrylink_cdc_usbser.inf";

bool dirHasBothInfs(const QDir &dir)
{
    return QFileInfo::exists(dir.filePath(QString::fromLatin1(kDapInfName))) &&
           QFileInfo::exists(dir.filePath(QString::fromLatin1(kCdcInfName)));
}

} // namespace

bool Win7DriverInstaller::isWindows7()
{
#ifdef Q_OS_WIN
    const auto ver = QOperatingSystemVersion::current();
    if (ver.type() == QOperatingSystemVersion::Windows && ver.majorVersion() == 6 &&
        ver.minorVersion() == 1)
    {
        return true;
    }
    return QSysInfo::productVersion().startsWith(QStringLiteral("7"));
#else
    return false;
#endif
}

QString Win7DriverInstaller::osDisplayName()
{
    return QSysInfo::prettyProductName();
}

QString Win7DriverInstaller::driverDirectory()
{
    const QString appDir = QCoreApplication::applicationDirPath();
    const QStringList candidates = {
        QDir(appDir).filePath(QStringLiteral("drivers/win7")),
        QDir(appDir).filePath(QStringLiteral("../packaging/windows/win7_drivers")),
        QDir::current().filePath(QStringLiteral("packaging/windows/win7_drivers")),
    };

    for (const QString &candidate : candidates)
    {
        const QDir dir(candidate);
        if (dirHasBothInfs(dir))
        {
            return dir.canonicalPath().isEmpty() ? dir.absolutePath() : dir.canonicalPath();
        }
    }
    return {};
}

bool Win7DriverInstaller::hasBundledDrivers()
{
    return !driverDirectory().isEmpty();
}

bool Win7DriverInstaller::installDriversElevated(QString *messageOut)
{
    auto setMsg = [messageOut](const QString &msg) {
        if (messageOut)
        {
            *messageOut = msg;
        }
    };

#ifdef Q_OS_WIN
    if (!isWindows7())
    {
        setMsg(QCoreApplication::translate(
            "Win7DriverInstaller",
            "Windows 10/11 natively supports MS OS 2.0 WinUSB and USB-CDC without drivers. "
            "Do not install Windows 7 INF drivers on Windows 10/11."));
        return false;
    }

    const QString drvDir = driverDirectory();
    if (drvDir.isEmpty())
    {
        setMsg(QCoreApplication::translate(
            "Win7DriverInstaller",
            "Driver INF package (cherrylink_dap_winusb.inf / cherrylink_cdc_usbser.inf) was not found."));
        return false;
    }

    const QDir dir(drvDir);
    const QString dapInf =
        QDir::toNativeSeparators(dir.filePath(QString::fromLatin1(kDapInfName)));
    const QString cdcInf =
        QDir::toNativeSeparators(dir.filePath(QString::fromLatin1(kCdcInfName)));

    const QString tempRoot = QStandardPaths::writableLocation(QStandardPaths::TempLocation);
    QDir workDir(QDir(tempRoot).filePath(QStringLiteral("CherryLinkWin7Drivers")));
    if (!workDir.mkpath(QStringLiteral(".")))
    {
        setMsg(QCoreApplication::translate(
            "Win7DriverInstaller",
            "Failed to create temporary driver staging directory."));
        return false;
    }

    const QString scriptPath =
        QDir::toNativeSeparators(workDir.filePath(QStringLiteral("install_drivers.bat")));
    QFile bat(scriptPath);
    if (!bat.open(QIODevice::WriteOnly | QIODevice::Truncate))
    {
        setMsg(QCoreApplication::translate(
                   "Win7DriverInstaller",
                   "Failed to create driver installer script: %1")
                   .arg(bat.errorString()));
        return false;
    }

    QTextStream out(&bat);
    out << "@echo off\r\n"
        << "echo Installing CherryLink WinUSB (CMSIS-DAP v2 / Bootloader) driver...\r\n"
        << "pnputil -i -a \"" << dapInf << "\"\r\n"
        << "echo.\r\n"
        << "echo Installing CherryLink USB-CDC (usbser.sys) serial driver...\r\n"
        << "pnputil -i -a \"" << cdcInf << "\"\r\n"
        << "echo.\r\n"
        << "echo Driver installation finished. Close this window or press any key.\r\n"
        << "pause\r\n";
    bat.close();

    const QString params = QStringLiteral("/C \"%1\"").arg(scriptPath);
    const std::wstring wParams = params.toStdWString();
    const HINSTANCE res = ShellExecuteW(
        nullptr, L"runas", L"cmd.exe", wParams.c_str(), nullptr, SW_SHOWNORMAL);
    if (reinterpret_cast<INT_PTR>(res) <= 32)
    {
        setMsg(QCoreApplication::translate(
            "Win7DriverInstaller",
            "Administrator elevation was cancelled or failed to start."));
        return false;
    }

    setMsg(QCoreApplication::translate(
        "Win7DriverInstaller",
        "Launched elevated Windows driver installer (pnputil). Follow prompts in the administrator console."));
    return true;
#else
    setMsg(QCoreApplication::translate(
        "Win7DriverInstaller",
        "Windows WinUSB/CDC driver installation is only applicable on Windows."));
    return false;
#endif
}

} // namespace CherryLink
