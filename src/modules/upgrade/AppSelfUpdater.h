#pragma once

#include <QByteArray>
#include <QString>
#include <QVector>

namespace CherryLink
{

class AppSelfUpdater final
{
public:
    enum class ReleasePlatform
    {
        Windows7 = 0,
        Windows10,
        Linux
    };

    struct ReleaseAssetCandidate
    {
        QString name;
        QString url;
        qint64 size = 0;

        bool isValid() const { return !name.isEmpty() && !url.isEmpty(); }
    };

    struct StageResult
    {
        bool ok = false;
        QString scriptPath;
        QString stagedPayloadPath;
        QString error;
    };

    static bool isWindowsInstallerFileName(const QString &fileName);

    static ReleaseAssetCandidate selectDesktopAsset(
        const QVector<ReleaseAssetCandidate> &assets,
        ReleasePlatform platform,
        bool preferAppImage = false,
        const QString &arch = QStringLiteral("x86_64"));

    static bool validateDownloadedPayload(const QString &fileName,
                                          const QByteArray &data,
                                          QString *errorOut = nullptr);

    static QString buildWindowsUpdateScript(qint64 waitPid,
                                            const QString &targetExePath,
                                            const QString &stagedPayloadPath,
                                            bool isZipArchive,
                                            const QString &backupDir);

    static QString buildLinuxUpdateScript(qint64 waitPid,
                                          const QString &targetExePath,
                                          const QString &stagedPayloadPath,
                                          bool isTarArchive,
                                          bool isDebPackage = false);

    static StageResult stageAndLaunchSelfUpdate(const QString &fileName,
                                                const QByteArray &payload,
                                                qint64 currentPid = 0,
                                                const QString &currentExePath = QString(),
                                                bool launchDetached = true);
};

} // namespace CherryLink
