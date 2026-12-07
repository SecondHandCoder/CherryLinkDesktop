#include "modules/upgrade/AppSelfUpdater.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QStandardPaths>
#include <QTextStream>

namespace CherryLink
{
namespace
{

QString quoteWinCmdArg(const QString &path)
{
    QString native = QDir::toNativeSeparators(path);
    native.replace(QLatin1Char('"'), QString());
    return native;
}

QString quoteShArg(const QString &path)
{
    QString escaped = path;
    escaped.replace(QLatin1Char('\''), QStringLiteral("'\"'\"'"));
    return QStringLiteral("'") + escaped + QStringLiteral("'");
}

bool containsArchMismatch(const QString &lowerName, const QString &arch)
{
    const QString cleanArch = arch.trimmed().toLower();
    const bool hostIsX64 =
        cleanArch.isEmpty() || cleanArch == QStringLiteral("x86_64") ||
        cleanArch == QStringLiteral("amd64") || cleanArch == QStringLiteral("x64");
    const bool hasArmToken =
        lowerName.contains(QStringLiteral("arm64")) ||
        lowerName.contains(QStringLiteral("aarch64"));
    if (hostIsX64 && hasArmToken)
    {
        return true;
    }

    const bool hostIsArm64 =
        cleanArch == QStringLiteral("arm64") || cleanArch == QStringLiteral("aarch64");
    const bool hasX64Token =
        lowerName.contains(QStringLiteral("x86_64")) ||
        lowerName.contains(QStringLiteral("amd64")) ||
        lowerName.contains(QStringLiteral("win64"));
    if (hostIsArm64 && hasX64Token)
    {
        return true;
    }

    return false;
}

bool containsOtherOsTokenForWindows(const QString &lowerName)
{
    return lowerName.contains(QStringLiteral("linux")) ||
           lowerName.contains(QStringLiteral("ubuntu")) ||
           lowerName.contains(QStringLiteral("debian")) ||
           lowerName.contains(QStringLiteral("appimage")) ||
           lowerName.endsWith(QStringLiteral(".tar.gz")) ||
           lowerName.endsWith(QStringLiteral(".tar.xz")) ||
           lowerName.endsWith(QStringLiteral(".tgz")) ||
           lowerName.endsWith(QStringLiteral(".deb")) ||
           lowerName.endsWith(QStringLiteral(".rpm")) ||
           lowerName.contains(QStringLiteral("macos")) ||
           lowerName.contains(QStringLiteral("darwin")) ||
           lowerName.endsWith(QStringLiteral(".dmg"));
}

bool containsOtherOsTokenForLinux(const QString &lowerName)
{
    const bool hasWinToken =
        lowerName.contains(QStringLiteral("-win")) ||
        lowerName.contains(QStringLiteral("_win")) ||
        lowerName.contains(QStringLiteral("win-")) ||
        lowerName.contains(QStringLiteral("win_")) ||
        lowerName.contains(QStringLiteral("win64")) ||
        lowerName.contains(QStringLiteral("win32")) ||
        lowerName.contains(QStringLiteral("win7")) ||
        lowerName.contains(QStringLiteral("win8")) ||
        lowerName.contains(QStringLiteral("win10")) ||
        lowerName.contains(QStringLiteral("win11")) ||
        lowerName.contains(QStringLiteral("windows"));

    return lowerName.endsWith(QStringLiteral(".exe")) ||
           lowerName.endsWith(QStringLiteral(".msi")) ||
           lowerName.endsWith(QStringLiteral(".zip")) ||
           hasWinToken ||
           lowerName.contains(QStringLiteral("setup")) ||
           lowerName.contains(QStringLiteral("macos")) ||
           lowerName.contains(QStringLiteral("darwin")) ||
           lowerName.endsWith(QStringLiteral(".dmg"));
}

} // namespace

bool AppSelfUpdater::isWindowsInstallerFileName(const QString &fileName)
{
    const QString lower = QFileInfo(fileName).fileName().toLower();
    if (!lower.endsWith(QStringLiteral(".exe")))
    {
        return false;
    }
    return lower.contains(QStringLiteral("setup")) ||
           lower.contains(QStringLiteral("installer"));
}

AppSelfUpdater::ReleaseAssetCandidate AppSelfUpdater::selectDesktopAsset(
    const QVector<ReleaseAssetCandidate> &assets,
    ReleasePlatform platform,
    bool preferAppImage,
    const QString &arch)
{
    ReleaseAssetCandidate best;
    int bestScore = 0; // Require strict score > 0 so cross-platform assets are never picked

    for (const ReleaseAssetCandidate &candidate : assets)
    {
        const QString cleanName = candidate.name.trimmed();
        const QString cleanUrl = candidate.url.trimmed();
        if (cleanName.isEmpty() || cleanUrl.isEmpty())
        {
            continue;
        }

        const QString lower = cleanName.toLower();
        if (containsArchMismatch(lower, arch))
        {
            continue;
        }

        const bool isCherryDesktop = lower.contains(QStringLiteral("cherrylinkdesktop"));
        int score = 0;

        if (platform == ReleasePlatform::Windows7 || platform == ReleasePlatform::Windows10)
        {
            if (containsOtherOsTokenForWindows(lower))
            {
                continue;
            }

            const bool isExe = lower.endsWith(QStringLiteral(".exe"));
            if (!isExe)
            {
                continue;
            }

            const bool isInstaller = isWindowsInstallerFileName(lower);
            const bool hasWin7Tag = lower.contains(QStringLiteral("win7"));
            const bool hasWin10Tag =
                lower.contains(QStringLiteral("win10")) ||
                lower.contains(QStringLiteral("win11")) ||
                lower.contains(QStringLiteral("qt6"));

            if (platform == ReleasePlatform::Windows7)
            {
                // Win7 / Win8 / Win8.1 must NEVER pick Qt6 Win10/Win11 packages
                if (hasWin10Tag)
                {
                    continue;
                }

                if (isCherryDesktop && isInstaller && hasWin7Tag)
                {
                    score = 70;
                }
                else if (isCherryDesktop && hasWin7Tag)
                {
                    score = 60;
                }
                else if (isCherryDesktop && isInstaller)
                {
                    score = 45;
                }
                else if (isInstaller && hasWin7Tag)
                {
                    score = 40;
                }
                else if (isCherryDesktop)
                {
                    score = 35;
                }
                else
                {
                    score = 20;
                }
            }
            else
            {
                if (isCherryDesktop && isInstaller && hasWin10Tag)
                {
                    score = 70;
                }
                else if (isCherryDesktop && hasWin10Tag)
                {
                    score = 60;
                }
                else if (isCherryDesktop && isInstaller && !hasWin7Tag)
                {
                    score = 50;
                }
                else if (isCherryDesktop && isInstaller && hasWin7Tag)
                {
                    // Fallback to Win7 installer if no Win10 installer was uploaded yet
                    score = 40;
                }
                else if (isCherryDesktop && !hasWin7Tag)
                {
                    score = 35;
                }
                else
                {
                    score = 25;
                }
            }
        }
        else
        {
            if (containsOtherOsTokenForLinux(lower))
            {
                continue;
            }

            const bool isDeb = lower.endsWith(QStringLiteral(".deb"));
            const bool isAppImage = lower.endsWith(QStringLiteral(".appimage"));
            const bool isTar = lower.endsWith(QStringLiteral(".tar.gz")) ||
                               lower.endsWith(QStringLiteral(".tgz")) ||
                               lower.endsWith(QStringLiteral(".tar.xz"));
            const bool hasUbuntuTag =
                lower.contains(QStringLiteral("ubuntu")) ||
                lower.contains(QStringLiteral("debian")) ||
                lower.contains(QStringLiteral("amd64"));

            if (preferAppImage)
            {
                if (isAppImage && isCherryDesktop)
                {
                    score = 70;
                }
                else if (isAppImage)
                {
                    score = 65;
                }
                else if (isDeb && isCherryDesktop)
                {
                    score = 55;
                }
                else if (isTar && isCherryDesktop)
                {
                    score = 40;
                }
            }
            else
            {
                if (isDeb && isCherryDesktop && hasUbuntuTag)
                {
                    score = 75;
                }
                else if (isDeb && isCherryDesktop)
                {
                    score = 70;
                }
                else if (isDeb)
                {
                    score = 60;
                }
                else if (isAppImage && isCherryDesktop)
                {
                    score = 45;
                }
                else if (isTar && isCherryDesktop)
                {
                    score = 35;
                }
                else if (isCherryDesktop && !lower.contains(QLatin1Char('.')))
                {
                    score = 25;
                }
            }
        }

        if (score > bestScore)
        {
            bestScore = score;
            best = candidate;
            best.name = cleanName;
            best.url = cleanUrl;
        }
    }

    return best;
}

bool AppSelfUpdater::validateDownloadedPayload(const QString &fileName,
                                               const QByteArray &data,
                                               QString *errorOut)
{
    auto fail = [errorOut](const QString &msg) -> bool {
        if (errorOut)
        {
            *errorOut = msg;
        }
        return false;
    };

    if (data.isEmpty())
    {
        return fail(QCoreApplication::translate("AppSelfUpdater",
                                                "Downloaded update package is empty."));
    }

    const QString lower = fileName.trimmed().toLower();
    if (lower.endsWith(QStringLiteral(".exe")))
    {
        if (data.size() < 64 || data.at(0) != 'M' || data.at(1) != 'Z')
        {
            return fail(QCoreApplication::translate(
                "AppSelfUpdater",
                "Invalid Windows executable payload (missing MZ header)."));
        }
        return true;
    }

    if (lower.endsWith(QStringLiteral(".deb")))
    {
        if (data.size() < 64 || !data.startsWith("!<arch>\n"))
        {
            return fail(QCoreApplication::translate(
                "AppSelfUpdater",
                "Invalid Debian package payload (missing ar archive header)."));
        }
        return true;
    }

    if (lower.endsWith(QStringLiteral(".zip")))
    {
        if (data.size() < 4 || data.at(0) != 'P' || data.at(1) != 'K')
        {
            return fail(QCoreApplication::translate(
                "AppSelfUpdater",
                "Invalid ZIP archive payload (missing PK header)."));
        }
        return true;
    }

    if (lower.endsWith(QStringLiteral(".appimage")) || !lower.contains(QLatin1Char('.')))
    {
        if (data.size() < 16 || data.at(0) != '\x7F' || data.at(1) != 'E' ||
            data.at(2) != 'L' || data.at(3) != 'F')
        {
            return fail(QCoreApplication::translate(
                "AppSelfUpdater",
                "Invalid Linux executable payload (missing ELF header)."));
        }
        return true;
    }

    if (lower.endsWith(QStringLiteral(".tar.gz")) || lower.endsWith(QStringLiteral(".tgz")))
    {
        if (data.size() < 4 || static_cast<unsigned char>(data.at(0)) != 0x1Fu ||
            static_cast<unsigned char>(data.at(1)) != 0x8Bu)
        {
            return fail(QCoreApplication::translate(
                "AppSelfUpdater",
                "Invalid tar.gz archive payload (missing GZIP header)."));
        }
        return true;
    }

    if (lower.endsWith(QStringLiteral(".tar.xz")))
    {
        if (data.size() < 6 || static_cast<unsigned char>(data.at(0)) != 0xFDu ||
            data.at(1) != '7' || data.at(2) != 'z' || data.at(3) != 'X' ||
            data.at(4) != 'Z' || data.at(5) != 0x00)
        {
            return fail(QCoreApplication::translate(
                "AppSelfUpdater",
                "Invalid tar.xz archive payload (missing XZ header)."));
        }
        return true;
    }

    return true;
}

QString AppSelfUpdater::buildWindowsUpdateScript(qint64 waitPid,
                                                 const QString &targetExePath,
                                                 const QString &stagedPayloadPath,
                                                 bool isZipArchive,
                                                 const QString &backupDir)
{
    const QFileInfo targetInfo(targetExePath);
    const QString installDir = quoteWinCmdArg(targetInfo.absolutePath());
    const QString targetExe = quoteWinCmdArg(targetExePath);
    const QString staged = quoteWinCmdArg(stagedPayloadPath);
    const QString bakExe = quoteWinCmdArg(
        backupDir.isEmpty()
            ? (targetExePath + QStringLiteral(".bak"))
            : (QDir(backupDir).filePath(targetInfo.fileName() + QStringLiteral(".bak"))));
    const bool isInstallerExe = !isZipArchive && isWindowsInstallerFileName(stagedPayloadPath);

    QString script;
    QTextStream out(&script);
    out << "@echo off\r\n"
        << "chcp 65001 >nul\r\n"
        << "setlocal enabledelayedexpansion\r\n"
        << "set \"TARGET_EXE=" << targetExe << "\"\r\n"
        << "set \"INSTALL_DIR=" << installDir << "\"\r\n"
        << "set \"STAGED_FILE=" << staged << "\"\r\n"
        << "set \"BACKUP_EXE=" << bakExe << "\"\r\n"
        << "set /a RETRIES=0\r\n"
        << ":wait_loop\r\n"
        << "tasklist /FI \"PID eq " << waitPid << "\" 2>nul | find \"" << waitPid
        << "\" >nul\r\n"
        << "if not errorlevel 1 (\r\n"
        << "    set /a RETRIES+=1\r\n"
        << "    if !RETRIES! GEQ 30 goto apply_update\r\n"
        << "    ping -n 2 127.0.0.1 >nul\r\n"
        << "    goto wait_loop\r\n"
        << ")\r\n"
        << ":apply_update\r\n";

    if (isInstallerExe)
    {
        // Elevate via UAC, install silently into the running directory (/D= last & unquoted),
        // wait until file replacement finishes, clean up staged installer, and relaunch updated exe.
        out << "powershell -NoProfile -ExecutionPolicy Bypass -Command "
            << "\"$p = Start-Process -FilePath $env:STAGED_FILE "
            << "-ArgumentList ('/S /D=' + $env:INSTALL_DIR) -Verb RunAs -Wait -PassThru; "
            << "if ($null -eq $p) { exit 1 } else { exit $p.ExitCode }\"\r\n"
            << "if errorlevel 1 (\r\n"
            << "    start \"\" \"%STAGED_FILE%\" /D=" << installDir << "\r\n"
            << "    endlocal\r\n"
            << "    del /Q \"%~f0\" >nul 2>&1\r\n"
            << "    exit /b 1\r\n"
            << ")\r\n"
            << "del /Q \"%STAGED_FILE%\" >nul 2>&1\r\n"
            << "start \"\" \"%TARGET_EXE%\"\r\n"
            << "endlocal\r\n"
            << "del /Q \"%~f0\" >nul 2>&1\r\n";
        return script;
    }

    out << "if exist \"%TARGET_EXE%\" (\r\n"
        << "    copy /Y \"%TARGET_EXE%\" \"%BACKUP_EXE%\" >nul\r\n"
        << ")\r\n";

    if (isZipArchive)
    {
        out << "powershell -NoProfile -ExecutionPolicy Bypass -Command "
            << "\"$z=$env:STAGED_FILE; $d=$env:INSTALL_DIR; "
            << "try { Add-Type -AssemblyName System.IO.Compression.FileSystem -ErrorAction Stop; "
            << "[System.IO.Compression.ZipFile]::ExtractToDirectory($z,$d,$true) } "
            << "catch { $sh=New-Object -ComObject Shell.Application; "
            << "$zip=$sh.NameSpace($z); $dst=$sh.NameSpace($d); "
            << "if(-not $zip -or -not $dst){ exit 1 }; "
            << "$dst.CopyHere($zip.Items(), 0x10 -bor 0x4) }\"\r\n"
            << "if errorlevel 1 (\r\n"
            << "    if exist \"%BACKUP_EXE%\" copy /Y \"%BACKUP_EXE%\" \"%TARGET_EXE%\" >nul\r\n"
            << "    exit /b 1\r\n"
            << ")\r\n";
    }
    else
    {
        out << "copy /Y \"%STAGED_FILE%\" \"%TARGET_EXE%\" >nul\r\n"
            << "if errorlevel 1 (\r\n"
            << "    if exist \"%BACKUP_EXE%\" copy /Y \"%BACKUP_EXE%\" \"%TARGET_EXE%\" >nul\r\n"
            << "    exit /b 1\r\n"
            << ")\r\n";
    }

    out << "del /Q \"%STAGED_FILE%\" >nul 2>&1\r\n"
        << "start \"\" \"%TARGET_EXE%\"\r\n"
        << "endlocal\r\n"
        << "del /Q \"%~f0\" >nul 2>&1\r\n";

    return script;
}

QString AppSelfUpdater::buildLinuxUpdateScript(qint64 waitPid,
                                               const QString &targetExePath,
                                               const QString &stagedPayloadPath,
                                               bool isTarArchive,
                                               bool isDebPackage)
{
    const QFileInfo targetInfo(targetExePath);
    const QString installDir = targetInfo.absolutePath();
    const QString backupExe = targetExePath + QStringLiteral(".bak");

    QString script;
    QTextStream out(&script);
    out << "#!/bin/sh\n"
        << "TARGET_EXE=" << quoteShArg(targetExePath) << "\n"
        << "INSTALL_DIR=" << quoteShArg(installDir) << "\n"
        << "STAGED_FILE=" << quoteShArg(stagedPayloadPath) << "\n"
        << "BACKUP_EXE=" << quoteShArg(backupExe) << "\n"
        << "RETRIES=0\n"
        << "while kill -0 " << waitPid << " 2>/dev/null; do\n"
        << "    RETRIES=$((RETRIES + 1))\n"
        << "    if [ \"$RETRIES\" -ge 30 ]; then break; fi\n"
        << "    sleep 1\n"
        << "done\n";

    if (isDebPackage)
    {
        out << "INSTALL_OK=0\n"
            << "if [ \"$(id -u)\" -eq 0 ]; then\n"
            << "    if command -v apt-get >/dev/null 2>&1; then\n"
            << "        apt-get install -y --reinstall \"$STAGED_FILE\" && INSTALL_OK=1\n"
            << "    else\n"
            << "        dpkg -i \"$STAGED_FILE\" && INSTALL_OK=1\n"
            << "    fi\n"
            << "elif command -v pkexec >/dev/null 2>&1; then\n"
            << "    if command -v apt-get >/dev/null 2>&1; then\n"
            << "        pkexec apt-get install -y --reinstall \"$STAGED_FILE\" && INSTALL_OK=1\n"
            << "    else\n"
            << "        pkexec dpkg -i \"$STAGED_FILE\" && INSTALL_OK=1\n"
            << "    fi\n"
            << "fi\n"
            << "rm -f \"$STAGED_FILE\"\n"
            << "if [ \"$INSTALL_OK\" -eq 1 ]; then\n"
            << "    if [ -x /opt/CherryLinkDesktop/CherryLinkDesktop ]; then\n"
            << "        nohup /opt/CherryLinkDesktop/CherryLinkDesktop >/dev/null 2>&1 &\n"
            << "    elif command -v cherrylinkdesktop >/dev/null 2>&1; then\n"
            << "        nohup cherrylinkdesktop >/dev/null 2>&1 &\n"
            << "    else\n"
            << "        nohup \"$TARGET_EXE\" >/dev/null 2>&1 &\n"
            << "    fi\n"
            << "fi\n"
            << "rm -f \"$0\"\n";
        return script;
    }

    out << "if [ -f \"$TARGET_EXE\" ]; then cp -f \"$TARGET_EXE\" \"$BACKUP_EXE\"; fi\n";

    if (isTarArchive)
    {
        out << "STRIP_FLAG=\"\"\n"
            << "FIRST_ENTRY=$(tar -tf \"$STAGED_FILE\" 2>/dev/null | head -n 1)\n"
            << "TOP_DIR=${FIRST_ENTRY%%/*}\n"
            << "if [ -n \"$TOP_DIR\" ] && [ \"$TOP_DIR\" != \".\" ] && [ \"$TOP_DIR\" != \"$FIRST_ENTRY\" ]; then\n"
            << "    NON_MATCH=$(tar -tf \"$STAGED_FILE\" 2>/dev/null | grep -v \"^${TOP_DIR}/\" | head -n 1)\n"
            << "    if [ -z \"$NON_MATCH\" ]; then STRIP_FLAG=\"--strip-components=1\"; fi\n"
            << "fi\n"
            << "if ! tar $STRIP_FLAG -xf \"$STAGED_FILE\" -C \"$INSTALL_DIR\"; then\n"
            << "    if [ -f \"$BACKUP_EXE\" ]; then mv -f \"$BACKUP_EXE\" \"$TARGET_EXE\"; fi\n"
            << "    exit 1\n"
            << "fi\n"
            << "chmod +x \"$INSTALL_DIR/dap-sidecar\" 2>/dev/null || true\n";
    }
    else
    {
        out << "chmod +x \"$STAGED_FILE\"\n"
            << "if ! mv -f \"$STAGED_FILE\" \"$TARGET_EXE\"; then\n"
            << "    if [ -f \"$BACKUP_EXE\" ]; then mv -f \"$BACKUP_EXE\" \"$TARGET_EXE\"; fi\n"
            << "    exit 1\n"
            << "fi\n";
    }

    out << "chmod +x \"$TARGET_EXE\" 2>/dev/null || true\n"
        << "rm -f \"$STAGED_FILE\"\n"
        << "nohup \"$TARGET_EXE\" >/dev/null 2>&1 &\n"
        << "rm -f \"$0\"\n";

    return script;
}

AppSelfUpdater::StageResult AppSelfUpdater::stageAndLaunchSelfUpdate(
    const QString &fileName,
    const QByteArray &payload,
    qint64 currentPid,
    const QString &currentExePath,
    bool launchDetached)
{
    StageResult result;
    const QString cleanFileName = QFileInfo(fileName).fileName();
    if (cleanFileName.isEmpty())
    {
        result.error = QCoreApplication::translate("AppSelfUpdater",
                                                   "Invalid update file name.");
        return result;
    }

    if (!validateDownloadedPayload(cleanFileName, payload, &result.error))
    {
        return result;
    }

    QString targetExe = currentExePath.trimmed();
    if (targetExe.isEmpty())
    {
#ifndef Q_OS_WIN
        const QString appImagePath = qEnvironmentVariable("APPIMAGE").trimmed();
        if (!appImagePath.isEmpty())
        {
            targetExe = appImagePath;
        }
#endif
        if (targetExe.isEmpty())
        {
            targetExe = QCoreApplication::applicationFilePath();
        }
    }
    if (targetExe.isEmpty())
    {
        result.error = QCoreApplication::translate(
            "AppSelfUpdater",
            "Cannot determine current executable path.");
        return result;
    }

    const qint64 pid = currentPid > 0 ? currentPid : QCoreApplication::applicationPid();

    const QString tempRoot = QStandardPaths::writableLocation(QStandardPaths::TempLocation);
    QDir updateDir(QDir(tempRoot).filePath(QStringLiteral("CherryLinkUpdate")));
    if (!updateDir.mkpath(QStringLiteral(".")))
    {
        result.error = QCoreApplication::translate(
                           "AppSelfUpdater",
                           "Failed to create staging directory: %1")
                           .arg(updateDir.absolutePath());
        return result;
    }

    const QString stagedPath = updateDir.filePath(cleanFileName);
    QFile payloadFile(stagedPath);
    if (!payloadFile.open(QIODevice::WriteOnly | QIODevice::Truncate))
    {
        result.error = QCoreApplication::translate(
                           "AppSelfUpdater",
                           "Failed to write update payload: %1")
                           .arg(payloadFile.errorString());
        return result;
    }
    if (payloadFile.write(payload) != payload.size())
    {
        result.error = QCoreApplication::translate(
            "AppSelfUpdater",
            "Failed to write complete update payload.");
        return result;
    }
    payloadFile.close();
    result.stagedPayloadPath = stagedPath;

    const QString lowerName = cleanFileName.toLower();
#ifdef Q_OS_WIN
    const bool isZip = lowerName.endsWith(QStringLiteral(".zip"));
    const QString scriptContent = buildWindowsUpdateScript(
        pid, targetExe, stagedPath, isZip, updateDir.absolutePath());
    const QString scriptPath = updateDir.filePath(QStringLiteral("apply_update.bat"));
#else
    const bool isDeb = lowerName.endsWith(QStringLiteral(".deb"));
    const bool isTar = lowerName.endsWith(QStringLiteral(".tar.gz")) ||
                       lowerName.endsWith(QStringLiteral(".tgz")) ||
                       lowerName.endsWith(QStringLiteral(".tar.xz"));
    const QString scriptContent =
        buildLinuxUpdateScript(pid, targetExe, stagedPath, isTar, isDeb);
    const QString scriptPath = updateDir.filePath(QStringLiteral("apply_update.sh"));
#endif

    QFile scriptFile(scriptPath);
    if (!scriptFile.open(QIODevice::WriteOnly | QIODevice::Truncate))
    {
        result.error = QCoreApplication::translate(
                           "AppSelfUpdater",
                           "Failed to write updater script: %1")
                           .arg(scriptFile.errorString());
        return result;
    }
    scriptFile.write(scriptContent.toUtf8());
    scriptFile.close();
#ifndef Q_OS_WIN
    scriptFile.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner |
                              QFileDevice::ExeOwner | QFileDevice::ReadGroup |
                              QFileDevice::ExeGroup | QFileDevice::ReadOther |
                              QFileDevice::ExeOther);
#endif
    result.scriptPath = scriptPath;

    if (launchDetached)
    {
#ifdef Q_OS_WIN
        const bool started = QProcess::startDetached(
            QStringLiteral("cmd.exe"),
            {QStringLiteral("/D"), QStringLiteral("/C"), QDir::toNativeSeparators(scriptPath)});
#else
        const bool started = QProcess::startDetached(
            QStringLiteral("/bin/sh"), {scriptPath});
#endif
        if (!started)
        {
            result.error = QCoreApplication::translate(
                "AppSelfUpdater",
                "Failed to launch updater script.");
            return result;
        }
    }

    result.ok = true;
    return result;
}

} // namespace CherryLink
