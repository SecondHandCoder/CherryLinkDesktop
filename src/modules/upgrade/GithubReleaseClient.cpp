#include "modules/upgrade/GithubReleaseClient.h"

#include "core/AppConfig.h"
#include "core/AppLog.h"
#include "core/HardwareTypes.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QOperatingSystemVersion>
#include <QRegularExpression>
#include <QSysInfo>
#include <QUrl>

#include <cmath>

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

QString decodeHtmlEntities(QString text)
{
    text.replace(QStringLiteral("&nbsp;"), QStringLiteral(" "));
    text.replace(QStringLiteral("&lt;"), QStringLiteral("<"));
    text.replace(QStringLiteral("&gt;"), QStringLiteral(">"));
    text.replace(QStringLiteral("&quot;"), QStringLiteral("\""));
    text.replace(QStringLiteral("&#39;"), QStringLiteral("'"));
    text.replace(QStringLiteral("&#x27;"), QStringLiteral("'"));
    text.replace(QStringLiteral("&amp;"), QStringLiteral("&"));
    return text;
}

QString extractBodyContentHtml(const QString &html)
{
    static const QRegularExpression startRe(
        QStringLiteral(R"(<div\b[^>]*data-test-selector\s*=\s*["']body-content["'][^>]*>)"),
        QRegularExpression::CaseInsensitiveOption);
    const QRegularExpressionMatch startMatch = startRe.match(html);
    if (!startMatch.hasMatch())
    {
        return QString();
    }

    const int contentStart = startMatch.capturedEnd();
    static const QRegularExpression divTagRe(QStringLiteral(R"(<div\b|</div\s*>)"),
                                             QRegularExpression::CaseInsensitiveOption);
    int depth = 1;
    int pos = contentStart;
    while (depth > 0)
    {
        const QRegularExpressionMatch tagMatch = divTagRe.match(html, pos);
        if (!tagMatch.hasMatch())
        {
            return QString();
        }
        if (tagMatch.captured(0).startsWith(QStringLiteral("</"), Qt::CaseInsensitive))
        {
            --depth;
            if (depth == 0)
            {
                return html.mid(contentStart, tagMatch.capturedStart() - contentStart);
            }
        }
        else
        {
            ++depth;
        }
        pos = tagMatch.capturedEnd();
    }
    return QString();
}

QString htmlFragmentToPlainText(QString fragment)
{
    static const QRegularExpression lineBreakRe(QStringLiteral(R"(<br\s*/?>)"),
                                                QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression blockEndRe(
        QStringLiteral(R"(</(?:p|li|h[1-6]|tr|div|blockquote|pre)\s*>)"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression listStartRe(QStringLiteral(R"(<li\b[^>]*>)"),
                                                QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression anyTagRe(QStringLiteral(R"(<[^>]+>)"));
    static const QRegularExpression multiBlankLineRe(QStringLiteral(R"(\n{3,})"));

    fragment.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    fragment.replace(QStringLiteral("\r"), QStringLiteral("\n"));
    fragment.replace(lineBreakRe, QStringLiteral("\n"));
    fragment.replace(blockEndRe, QStringLiteral("\n"));
    fragment.replace(listStartRe, QStringLiteral("• "));
    fragment.remove(anyTagRe);
    fragment = decodeHtmlEntities(fragment);

    QStringList lines = fragment.split(QLatin1Char('\n'));
    for (QString &line : lines)
    {
        line = line.trimmed();
    }
    QString normalized = lines.join(QLatin1Char('\n'));
    normalized.replace(multiBlankLineRe, QStringLiteral("\n\n"));
    return normalized.trimmed();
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
    const QString proxyStr = AppConfig::instance().proxyUrl().trimmed();
    if (proxyStr.isEmpty())
    {
        m_nam->setProxy(QNetworkProxy::DefaultProxy);
        return;
    }

    QString normalizedProxy = proxyStr;
    if (!normalizedProxy.contains(QStringLiteral("://")))
    {
        normalizedProxy.prepend(QStringLiteral("http://"));
    }

    const QUrl url(normalizedProxy);
    if (!url.isValid() || url.host().isEmpty())
    {
        m_nam->setProxy(QNetworkProxy::DefaultProxy);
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

bool GithubReleaseClient::selectBestAsset(const QVector<AppSelfUpdater::ReleaseAssetCandidate> &assets,
                                          ReleaseAssetKind kind,
                                          GithubReleaseInfo &outInfo)
{
    outInfo.assetName.clear();
    outInfo.assetUrl.clear();
    outInfo.assetSize = 0;

    if (kind == ReleaseAssetKind::Firmware)
    {
        int bestScore = 0;
        for (const AppSelfUpdater::ReleaseAssetCandidate &asset : assets)
        {
            if (!asset.isValid())
            {
                continue;
            }

            int score = 0;
            const bool isBin = asset.name.endsWith(QStringLiteral(".bin"), Qt::CaseInsensitive);
            const bool isHex = asset.name.endsWith(QStringLiteral(".hex"), Qt::CaseInsensitive);
            const bool isBootApp =
                asset.name.contains(QStringLiteral("BootApp"), Qt::CaseInsensitive);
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
                outInfo.assetName = asset.name;
                outInfo.assetUrl = asset.url;
                outInfo.assetSize = asset.size;
            }
        }
        return !outInfo.assetName.isEmpty() && !outInfo.assetUrl.isEmpty();
    }

#ifdef Q_OS_WIN
    const bool isWin10OrNewer = (QOperatingSystemVersion::current().majorVersion() >= 10);
    const AppSelfUpdater::ReleasePlatform platform =
        isWin10OrNewer ? AppSelfUpdater::ReleasePlatform::Windows10
                       : AppSelfUpdater::ReleasePlatform::Windows7;
    const bool preferAppImage = false;
#else
    const AppSelfUpdater::ReleasePlatform platform = AppSelfUpdater::ReleasePlatform::Linux;
    const bool preferAppImage = qEnvironmentVariableIsSet("APPIMAGE");
#endif
    const AppSelfUpdater::ReleaseAssetCandidate selected =
        AppSelfUpdater::selectDesktopAsset(assets,
                                           platform,
                                           preferAppImage,
                                           QSysInfo::currentCpuArchitecture());
    if (!selected.isValid())
    {
        return false;
    }

    outInfo.assetName = selected.name;
    outInfo.assetUrl = selected.url;
    outInfo.assetSize = selected.size;
    return true;
}

bool GithubReleaseClient::parseWebReleasePage(const QString &repo,
                                              const QUrl &finalUrl,
                                              const QByteArray &htmlBytes,
                                              GithubReleaseInfo &outInfo)
{
    outInfo = GithubReleaseInfo {};
    const QString html = QString::fromUtf8(htmlBytes);

    static const QRegularExpression pathTagRe(QStringLiteral(R"(/releases/tag/([^/?#]+))"));
    const QRegularExpressionMatch urlMatch = pathTagRe.match(finalUrl.path());
    if (urlMatch.hasMatch())
    {
        outInfo.tagName =
            QUrl::fromPercentEncoding(urlMatch.captured(1).toUtf8()).trimmed();
    }

    if (outInfo.tagName.isEmpty())
    {
        static const QRegularExpression expandedTagRe(
            QStringLiteral(R"(/releases/expanded_assets/([^"'?#<>\s]+))"));
        const QRegularExpressionMatch expMatch = expandedTagRe.match(html);
        if (expMatch.hasMatch())
        {
            outInfo.tagName =
                QUrl::fromPercentEncoding(expMatch.captured(1).toUtf8()).trimmed();
        }
    }

    if (outInfo.tagName.isEmpty())
    {
        static const QRegularExpression htmlTagRe(
            QStringLiteral(R"(/releases/tag/([^"'?#<>\s]+))"));
        const QRegularExpressionMatch htmlMatch = htmlTagRe.match(html);
        if (htmlMatch.hasMatch())
        {
            outInfo.tagName =
                QUrl::fromPercentEncoding(htmlMatch.captured(1).toUtf8()).trimmed();
        }
    }

    if (outInfo.tagName.isEmpty())
    {
        return false;
    }

    static const QRegularExpression ogTitleRe(
        QStringLiteral(R"(<meta\b[^>]*property\s*=\s*["']og:title["'][^>]*content\s*=\s*["']([^"']*)["'])"),
        QRegularExpression::CaseInsensitiveOption);
    const QRegularExpressionMatch titleMatch = ogTitleRe.match(html);
    if (titleMatch.hasMatch())
    {
        QString title = decodeHtmlEntities(titleMatch.captured(1)).trimmed();
        if (title.startsWith(QStringLiteral("Release "), Qt::CaseInsensitive))
        {
            title = title.mid(8).trimmed();
        }
        const QString repoSuffix = QStringLiteral(" · %1").arg(repo.trimmed());
        if (!repo.trimmed().isEmpty() && title.endsWith(repoSuffix, Qt::CaseInsensitive))
        {
            title.chop(repoSuffix.size());
            title = title.trimmed();
        }
        outInfo.releaseName = title;
    }
    if (outInfo.releaseName.isEmpty())
    {
        outInfo.releaseName = outInfo.tagName;
    }

    const QString bodyHtml = extractBodyContentHtml(html);
    if (!bodyHtml.isEmpty())
    {
        outInfo.releaseNotes = htmlFragmentToPlainText(bodyHtml);
    }

    if (outInfo.releaseNotes.isEmpty())
    {
        static const QRegularExpression ogDescRe(
            QStringLiteral(R"(<meta\b[^>]*property\s*=\s*["']og:description["'][^>]*content\s*=\s*["']([^"']*)["'])"),
            QRegularExpression::CaseInsensitiveOption);
        const QRegularExpressionMatch descMatch = ogDescRe.match(html);
        if (descMatch.hasMatch())
        {
            outInfo.releaseNotes = decodeHtmlEntities(descMatch.captured(1)).trimmed();
        }
    }

    return true;
}

QVector<AppSelfUpdater::ReleaseAssetCandidate>
GithubReleaseClient::parseExpandedAssetsHtml(const QByteArray &htmlBytes, QString *publishedAtOut)
{
    if (publishedAtOut)
    {
        publishedAtOut->clear();
    }

    const QString html = QString::fromUtf8(htmlBytes);
    QVector<AppSelfUpdater::ReleaseAssetCandidate> candidates;

    static const QRegularExpression liBlockRe(
        QStringLiteral(R"(<li\b[^>]*>.*?</li>)"),
        QRegularExpression::DotMatchesEverythingOption | QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression hrefRe(
        QStringLiteral(R"(href\s*=\s*["'](/[^"']+/releases/download/[^"']+)["'])"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression sizeRe(
        QStringLiteral(R"(>\s*([0-9]+(?:\.[0-9]+)?)\s*(Bytes|B|KB|MB|GB)\s*<)"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression timeRe(
        QStringLiteral(R"(<relative-time\b[^>]*datetime\s*=\s*["']([^"']+)["'])"),
        QRegularExpression::CaseInsensitiveOption);

    auto appendCandidate = [&candidates](const QString &rawHref, qint64 sizeBytes) {
        const QString href = decodeHtmlEntities(rawHref).trimmed();
        const int slashIdx = href.lastIndexOf(QLatin1Char('/'));
        if (slashIdx < 0 || slashIdx + 1 >= href.size())
        {
            return;
        }
        const QString encodedName = href.mid(slashIdx + 1);
        const int queryIdx = encodedName.indexOf(QLatin1Char('?'));
        const QString cleanEncodedName =
            (queryIdx >= 0) ? encodedName.left(queryIdx) : encodedName;

        AppSelfUpdater::ReleaseAssetCandidate c;
        c.name = QUrl::fromPercentEncoding(cleanEncodedName.toUtf8()).trimmed();
        c.url = QStringLiteral("https://github.com") + href;
        c.size = sizeBytes;
        if (c.isValid())
        {
            candidates.push_back(c);
        }
    };

    QRegularExpressionMatchIterator liIt = liBlockRe.globalMatch(html);
    while (liIt.hasNext())
    {
        const QString liHtml = liIt.next().captured(0);
        const QRegularExpressionMatch hrefMatch = hrefRe.match(liHtml);
        if (!hrefMatch.hasMatch())
        {
            continue;
        }

        qint64 estimatedBytes = 0;
        const QRegularExpressionMatch sizeMatch = sizeRe.match(liHtml);
        if (sizeMatch.hasMatch())
        {
            bool ok = false;
            const double num = sizeMatch.captured(1).toDouble(&ok);
            if (ok && num > 0.0)
            {
                const QString unit = sizeMatch.captured(2).toUpper();
                double factor = 1.0;
                if (unit == QStringLiteral("KB"))
                {
                    factor = 1024.0;
                }
                else if (unit == QStringLiteral("MB"))
                {
                    factor = 1024.0 * 1024.0;
                }
                else if (unit == QStringLiteral("GB"))
                {
                    factor = 1024.0 * 1024.0 * 1024.0;
                }
                estimatedBytes = static_cast<qint64>(std::llround(num * factor));
            }
        }

        if (publishedAtOut && publishedAtOut->isEmpty())
        {
            const QRegularExpressionMatch timeMatch = timeRe.match(liHtml);
            if (timeMatch.hasMatch())
            {
                *publishedAtOut = timeMatch.captured(1).trimmed();
            }
        }

        appendCandidate(hrefMatch.captured(1), estimatedBytes);
    }

    if (candidates.isEmpty())
    {
        QRegularExpressionMatchIterator hrefIt = hrefRe.globalMatch(html);
        while (hrefIt.hasNext())
        {
            appendCandidate(hrefIt.next().captured(1), 0);
        }
    }

    return candidates;
}

QString GithubReleaseClient::formatApiFailureReason(int httpStatus,
                                                    const QByteArray &responseBody,
                                                    const QString &qtErrorString,
                                                    bool rateLimitRemainingZero)
{
    const QString bodyText = QString::fromUtf8(responseBody);
    const bool mentionsRateLimit =
        bodyText.contains(QStringLiteral("rate limit"), Qt::CaseInsensitive) ||
        qtErrorString.contains(QStringLiteral("rate limit"), Qt::CaseInsensitive);

    if (httpStatus == 403 && (rateLimitRemainingZero || mentionsRateLimit))
    {
        return QStringLiteral("GitHub API rate limit exceeded (HTTP 403)");
    }
    if (httpStatus == 404)
    {
        return QStringLiteral("No published release found (HTTP 404)");
    }
    if (httpStatus > 0)
    {
        return QStringLiteral("HTTP %1: %2").arg(httpStatus).arg(qtErrorString);
    }
    return qtErrorString;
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

    const quint64 seq = ++m_checkSeq;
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
    connect(m_checkReply, &QNetworkReply::finished, this, [this, seq, configuredRepo, kind]() {
        QNetworkReply *reply = m_checkReply;
        m_checkReply = nullptr;
        if (!reply)
        {
            return;
        }
        reply->deleteLater();
        if (seq != m_checkSeq)
        {
            return;
        }

        const QByteArray payload = reply->readAll();
        const int httpStatus =
            reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray rateRem = reply->rawHeader("X-RateLimit-Remaining");
        const bool rateLimitRemainingZero = (!rateRem.isEmpty() && rateRem.trimmed() == "0");

        if (reply->error() != QNetworkReply::NoError)
        {
            const QString apiReason =
                formatApiFailureReason(httpStatus, payload, reply->errorString(), rateLimitRemainingZero);
            AppLog::instance().warning(
                QStringLiteral("Update"),
                QStringLiteral("GitHub REST API check failed for %1 (%2), falling back to web release page.")
                    .arg(configuredRepo, apiReason));
            startWebFallbackCheck(seq, configuredRepo, kind, apiReason);
            return;
        }

        QJsonParseError parseErr {};
        const QJsonDocument doc = QJsonDocument::fromJson(payload, &parseErr);
        if (parseErr.error != QJsonParseError::NoError || !doc.isObject())
        {
            const QString apiReason = QStringLiteral("Invalid GitHub API JSON response");
            AppLog::instance().warning(
                QStringLiteral("Update"),
                QStringLiteral("GitHub REST API returned invalid JSON for %1, falling back to web release page.")
                    .arg(configuredRepo));
            startWebFallbackCheck(seq, configuredRepo, kind, apiReason);
            return;
        }

        const QJsonObject obj = doc.object();
        GithubReleaseInfo info;
        info.tagName = obj.value(QStringLiteral("tag_name")).toString().trimmed();
        info.releaseName = obj.value(QStringLiteral("name")).toString().trimmed();
        info.releaseNotes = obj.value(QStringLiteral("body")).toString();
        info.publishedAt = obj.value(QStringLiteral("published_at")).toString();

        const QJsonArray assets = obj.value(QStringLiteral("assets")).toArray();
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
        selectBestAsset(candidates, kind, info);

        if (!info.isValid())
        {
            const QString apiReason = QStringLiteral("GitHub release has empty tag_name");
            AppLog::instance().warning(
                QStringLiteral("Update"),
                QStringLiteral("GitHub REST API returned empty tag for %1, falling back to web release page.")
                    .arg(configuredRepo));
            startWebFallbackCheck(seq, configuredRepo, kind, apiReason);
            return;
        }

        emit latestReleaseReady(info);
    });
}

void GithubReleaseClient::startWebFallbackCheck(quint64 seq,
                                                const QString &repo,
                                                ReleaseAssetKind kind,
                                                const QString &apiFailureReason)
{
    if (seq != m_checkSeq)
    {
        return;
    }

    const QString webUrl = QStringLiteral("https://github.com/%1/releases/latest").arg(repo);
    QNetworkRequest req {QUrl(webUrl)};
    req.setRawHeader("Accept", "text/html,application/xhtml+xml");
    req.setRawHeader("User-Agent", "CherryLinkDesktop");
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                     QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setTransferTimeout(15000);

    m_checkReply = m_nam->get(req);
    connect(m_checkReply,
            &QNetworkReply::finished,
            this,
            [this, seq, repo, kind, apiFailureReason]() {
                QNetworkReply *reply = m_checkReply;
                m_checkReply = nullptr;
                if (!reply)
                {
                    return;
                }
                reply->deleteLater();
                if (seq != m_checkSeq)
                {
                    return;
                }

                if (reply->error() != QNetworkReply::NoError)
                {
                    const int status =
                        reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                    const QString webErr = (status > 0)
                                               ? QStringLiteral("web HTTP %1: %2")
                                                     .arg(status)
                                                     .arg(reply->errorString())
                                               : QStringLiteral("web: %1").arg(reply->errorString());
                    const QString combined =
                        QStringLiteral("%1 (%2)").arg(apiFailureReason, webErr);
                    AppLog::instance().error(
                        QStringLiteral("Update"),
                        QStringLiteral("Release check failed for %1: %2").arg(repo, combined));
                    emit checkFailed(combined);
                    return;
                }

                const QByteArray html = reply->readAll();
                GithubReleaseInfo webInfo;
                if (!parseWebReleasePage(repo, reply->url(), html, webInfo))
                {
                    const QString combined = QStringLiteral("%1 (web: release tag not found)")
                                                 .arg(apiFailureReason);
                    AppLog::instance().error(
                        QStringLiteral("Update"),
                        QStringLiteral("Web fallback release parse failed for %1: %2")
                            .arg(repo, combined));
                    emit checkFailed(combined);
                    return;
                }

                startWebAssetsFetch(seq, repo, kind, webInfo, apiFailureReason);
            });
}

void GithubReleaseClient::startWebAssetsFetch(quint64 seq,
                                              const QString &repo,
                                              ReleaseAssetKind kind,
                                              const GithubReleaseInfo &partialInfo,
                                              const QString &apiFailureReason)
{
    if (seq != m_checkSeq)
    {
        return;
    }

    const QString encodedTag = QString::fromUtf8(QUrl::toPercentEncoding(partialInfo.tagName));
    const QString assetsUrl =
        QStringLiteral("https://github.com/%1/releases/expanded_assets/%2").arg(repo, encodedTag);
    QNetworkRequest req {QUrl(assetsUrl)};
    req.setRawHeader("Accept", "text/html,application/xhtml+xml");
    req.setRawHeader("User-Agent", "CherryLinkDesktop");
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                     QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setTransferTimeout(15000);

    m_checkReply = m_nam->get(req);
    connect(m_checkReply,
            &QNetworkReply::finished,
            this,
            [this, seq, repo, kind, partialInfo, apiFailureReason]() {
                QNetworkReply *reply = m_checkReply;
                m_checkReply = nullptr;
                if (!reply)
                {
                    return;
                }
                reply->deleteLater();
                if (seq != m_checkSeq)
                {
                    return;
                }

                GithubReleaseInfo info = partialInfo;
                if (reply->error() != QNetworkReply::NoError)
                {
                    AppLog::instance().warning(
                        QStringLiteral("Update"),
                        QStringLiteral("Web expanded_assets fetch failed for %1@%2 (%3); emitting tag/notes without asset.")
                            .arg(repo, info.tagName, reply->errorString()));
                    emit latestReleaseReady(info);
                    return;
                }

                const QByteArray html = reply->readAll();
                QString publishedAt;
                const QVector<AppSelfUpdater::ReleaseAssetCandidate> assets =
                    parseExpandedAssetsHtml(html, &publishedAt);
                if (!publishedAt.isEmpty())
                {
                    info.publishedAt = publishedAt;
                }
                selectBestAsset(assets, kind, info);

                AppLog::instance().info(
                    QStringLiteral("Update"),
                    QStringLiteral("Web fallback check succeeded for %1 -> %2 (asset: %3, reason: %4).")
                        .arg(repo,
                             info.tagName,
                             info.assetName.isEmpty() ? QStringLiteral("none") : info.assetName,
                             apiFailureReason));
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
