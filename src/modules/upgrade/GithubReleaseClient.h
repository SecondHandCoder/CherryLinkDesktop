#pragma once

#include "modules/upgrade/AppSelfUpdater.h"

#include <QByteArray>
#include <QMetaType>
#include <QObject>
#include <QString>
#include <QUrl>
#include <QVector>
#include <QtGlobal>

class QNetworkAccessManager;
class QNetworkReply;

namespace CherryLink
{

struct GithubReleaseInfo
{
    QString tagName;      // e.g. "v20261129"
    QString releaseName;
    QString releaseNotes;
    QString publishedAt;
    QString assetName;    // e.g. "CherryLinkBootApp20261129.bin"
    QString assetUrl;
    qint64 assetSize = 0;

    bool isValid() const { return !tagName.isEmpty(); }
};

/**
 * @brief 基于 Qt6::Network 的异步 GitHub Release 检查与固件流式下载器
 *        支持自定义下载镜像前缀与 HTTP/SOCKS5 代理
 */
class GithubReleaseClient final : public QObject
{
    Q_OBJECT

public:
    enum class ReleaseAssetKind
    {
        Firmware = 0,
        DesktopApp
    };

    explicit GithubReleaseClient(QObject *parent = nullptr);

    void checkLatestRelease(const QString &repoOverride = QString(),
                            ReleaseAssetKind kind = ReleaseAssetKind::Firmware);
    void downloadAsset(const QString &rawUrl, const QString &fileName);
    void abortDownload();

    static bool selectBestAsset(const QVector<AppSelfUpdater::ReleaseAssetCandidate> &assets,
                                ReleaseAssetKind kind,
                                GithubReleaseInfo &outInfo);
    static bool parseWebReleasePage(const QString &repo,
                                    const QUrl &finalUrl,
                                    const QByteArray &htmlBytes,
                                    GithubReleaseInfo &outInfo);
    static QVector<AppSelfUpdater::ReleaseAssetCandidate>
    parseExpandedAssetsHtml(const QByteArray &htmlBytes, QString *publishedAtOut = nullptr);
    static QString formatApiFailureReason(int httpStatus,
                                          const QByteArray &responseBody,
                                          const QString &qtErrorString,
                                          bool rateLimitRemainingZero = false);

signals:
    void checkStarted();
    void latestReleaseReady(const CherryLink::GithubReleaseInfo &info);
    void checkFailed(const QString &error);

    void downloadProgress(qint64 bytesReceived, qint64 bytesTotal);
    void downloadCompleted(const QByteArray &data, const QString &fileName);
    void downloadFailed(const QString &error);

private:
    void applyProxySettings();
    QString applyMirrorPrefix(const QString &url) const;
    void startWebFallbackCheck(quint64 seq,
                               const QString &repo,
                               ReleaseAssetKind kind,
                               const QString &apiFailureReason);
    void startWebAssetsFetch(quint64 seq,
                             const QString &repo,
                             ReleaseAssetKind kind,
                             const GithubReleaseInfo &partialInfo,
                             const QString &apiFailureReason);

    QNetworkAccessManager *m_nam = nullptr;
    QNetworkReply *m_checkReply = nullptr;
    QNetworkReply *m_downloadReply = nullptr;
    ReleaseAssetKind m_pendingKind = ReleaseAssetKind::Firmware;
    quint64 m_checkSeq = 0;
};

} // namespace CherryLink

Q_DECLARE_METATYPE(CherryLink::GithubReleaseInfo)
