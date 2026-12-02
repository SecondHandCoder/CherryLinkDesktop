#include "modules/upgrade/GithubReleaseClient.h"

#include "core/AppConfig.h"
#include "core/HardwareTypes.h"
#include "modules/upgrade/AppSelfUpdater.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QOperatingSystemVersion>
#include <QSysInfo>
#include <QUrl>
#include <QVector>

namespace CherryLink
{
namespace
{

qint64 jsonToInt64(const QJsonValue &val, qint64 defaultValue = 0)
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    return val.toInteger(defaultValue);
#else
    return val.isDouble() ? static_cast<qint64>(val.toDouble()) : defaultValue;
#endif
}

} // namespace

GithubReleaseClient::GithubReleaseClient(QObject *parent)
    : QObject(parent)
{
    qRegisterMetaType<GithubReleaseInfo>("CherryLink::GithubReleaseInfo");
    m_nam = new QNetworkAccessManager(this);
}

void GithubReleaseClient::applyProxySettings()
{
    const QString proxyStr = AppConfig::instance().proxyUrl();
    if (proxyStr.isEmpty())
    {
        m_nam->setProxy(QNetworkProxy::NoProxy);
        return;
    }

    const QUrl url(proxyStr);
    if (!url.isValid() || url.host().isEmpty())
    {
        m_nam->setProxy(QNetworkProxy::NoProxy);
        return;
    }

    QNetworkProxy::ProxyType type = QNetworkProxy::HttpProxy;
    if (url.scheme().startsWith(QStringLiteral("socks"), Qt::CaseInsensitive))
    {
        type = QNetworkProxy::Socks5Proxy;
    }

    QNetworkProxy proxy(type,
                        url.host(),
                        static_cast<quint16>(url.port(type == QNetworkProxy::Socks5Proxy ? 1080 : 8080)),
                        url.userName(),
                        url.password());
    m_nam->setProxy(proxy);
}

QString GithubReleaseClient::applyMirrorPrefix(const QString &url) const
{
    QString prefix = AppConfig::instance().githubMirrorPrefix().trimmed();
    if (prefix.isEmpty())
    {
        return url;
    }
    if (!prefix.endsWith(QLatin1Char('/')))
    {
        prefix += QLatin1Char('/');
    }
    return prefix + url;
}

void GithubReleaseClient::checkLatestRelease(const QString &repoOverride,
                                               ReleaseAssetKind kind)
{
    if (m_checkReply)
    {
        m_checkReply->abort();
        m_checkReply->deleteLater();
        m_checkReply = nullptr;
    }

    m_pendingKind = kind;
    applyProxySettings();
    emit checkStarted();

    const QString configuredRepo = repoOverride.trimmed().isEmpty()
                                       ? AppConfig::instance().githubRepo()
                                       : repoOverride.trimmed();
    const QString apiUrl =
        QString::fromLatin1(ProtocolConstants::kGithubApiLatestTemplate).arg(configuredRepo);

    QNetworkRequest req {QUrl(apiUrl)};
    req.setRawHeader("Accept", "application/vnd.github+json");
    req.setRawHeader("User-Agent", "CherryLinkDesktop");
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                     QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setTransferTimeout(12000);

    m_checkReply = m_nam->get(req);
    connect(m_checkReply, &QNetworkReply::finished, this, [this]() {
        QNetworkReply *reply = m_checkReply;
        m_checkReply = nullptr;
        if (!reply)
        {
            return;
        }
        reply->deleteLater();

        if (reply->error() != QNetworkReply::NoError)
        {
            emit checkFailed(reply->errorString());
            return;
        }

        const QByteArray payload = reply->readAll();
        QJsonParseError parseErr {};
        const QJsonDocument doc = QJsonDocument::fromJson(payload, &parseErr);
        if (parseErr.error != QJsonParseError::NoError || !doc.isObject())
        {
            emit checkFailed(QStringLiteral("Invalid GitHub API JSON response"));
            return;
        }

        const QJsonObject obj = doc.object();
        GithubReleaseInfo info;
        info.tagName = obj.value(QStringLiteral("tag_name")).toString().trimmed();
        info.releaseName = obj.value(QStringLiteral("name")).toString().trimmed();
        info.releaseNotes = obj.value(QStringLiteral("body")).toString();
        info.publishedAt = obj.value(QStringLiteral("published_at")).toString();

        // Pick best asset matching the requested release kind and host platform.
        const QJsonArray assets = obj.value(QStringLiteral("assets")).toArray();
        const ReleaseAssetKind expectedKind = m_pendingKind;
        if (expectedKind == ReleaseAssetKind::Firmware)
        {
            int bestScore = 0;
            for (const QJsonValue &val : assets)
            {
                const QJsonObject asset = val.toObject();
                const QString name = asset.value(QStringLiteral("name")).toString();
                const QString dlUrl = asset.value(QStringLiteral("browser_download_url")).toString();
                const qint64 sz = jsonToInt64(asset.value(QStringLiteral("size")));
                if (name.isEmpty() || dlUrl.isEmpty())
                {
                    continue;
                }

                int score = 0;
                const bool isBin = name.endsWith(QStringLiteral(".bin"), Qt::CaseInsensitive);
                const bool isHex = name.endsWith(QStringLiteral(".hex"), Qt::CaseInsensitive);
                const bool isBootApp =
                    name.contains(QStringLiteral("BootApp"), Qt::CaseInsensitive);
                if (isBin && isBootApp)
                {
                    score = 40;
                }
                else if (isBin)
                {
                    score = 30;
                }
                else if (isHex && isBootApp)
                {
                    score = 20;
                }
                else if (isHex)
                {
                    score = 10;
                }

                if (score > bestScore)
                {
                    bestScore = score;
                    info.assetName = name;
                    info.assetUrl = dlUrl;
                    info.assetSize = sz;
                }
            }
        }
        else
        {
            QVector<AppSelfUpdater::ReleaseAssetCandidate> candidates;
            candidates.reserve(assets.size());
            for (const QJsonValue &val : assets)
            {
                const QJsonObject asset = val.toObject();
                AppSelfUpdater::ReleaseAssetCandidate c;
                c.name = asset.value(QStringLiteral("name")).toString();
                c.url = asset.value(QStringLiteral("browser_download_url")).toString();
                c.size = jsonToInt64(asset.value(QStringLiteral("size")));
                if (c.isValid())
                {
                    candidates.push_back(c);
                }
            }

#ifdef Q_OS_WIN
            const bool isWin10OrNewer = (QOperatingSystemVersion::current().majorVersion() >= 10);
            const AppSelfUpdater::ReleasePlatform platform =
                isWin10OrNewer ? AppSelfUpdater::ReleasePlatform::Windows10
                               : AppSelfUpdater::ReleasePlatform::Windows7;
            const bool preferAppImage = false;
#else
            const AppSelfUpdater::ReleasePlatform platform =
                AppSelfUpdater::ReleasePlatform::Linux;
            const bool preferAppImage = qEnvironmentVariableIsSet("APPIMAGE");
#endif
            const AppSelfUpdater::ReleaseAssetCandidate selected =
                AppSelfUpdater::selectDesktopAsset(candidates,
                                                   platform,
                                                   preferAppImage,
                                                   QSysInfo::currentCpuArchitecture());
            if (selected.isValid())
            {
                info.assetName = selected.name;
                info.assetUrl = selected.url;
                info.assetSize = selected.size;
            }
        }

        if (!info.isValid())
        {
            emit checkFailed(QStringLiteral("GitHub release has empty tag_name"));
            return;
        }

        emit latestReleaseReady(info);
    });
}

void GithubReleaseClient::downloadAsset(const QString &rawUrl, const QString &fileName)
{
    abortDownload();
    applyProxySettings();

    const QString finalUrl = applyMirrorPrefix(rawUrl);
    QNetworkRequest req {QUrl(finalUrl)};
    req.setRawHeader("User-Agent", "CherryLinkDesktop");
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                     QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setTransferTimeout(60000);

    m_downloadReply = m_nam->get(req);
    connect(m_downloadReply,
            &QNetworkReply::downloadProgress,
            this,
            &GithubReleaseClient::downloadProgress);

    connect(m_downloadReply, &QNetworkReply::finished, this, [this, fileName]() {
        QNetworkReply *reply = m_downloadReply;
        m_downloadReply = nullptr;
        if (!reply)
        {
            return;
        }
        reply->deleteLater();

        if (reply->error() != QNetworkReply::NoError)
        {
            emit downloadFailed(reply->errorString());
            return;
        }
        emit downloadCompleted(reply->readAll(), fileName);
    });
}

void GithubReleaseClient::abortDownload()
{
    if (m_downloadReply)
    {
        m_downloadReply->abort();
        m_downloadReply->deleteLater();
        m_downloadReply = nullptr;
    }
}

} // namespace CherryLink
