#include "core/AppConfig.h"

#include <QSettings>

namespace CherryLink
{
namespace
{
constexpr const char *kKeyTheme = "ui/theme";
constexpr const char *kKeyLanguage = "ui/language";
constexpr const char *kKeySerialFloating = "ui/serial_floating";
constexpr const char *kKeySerialWinWidth = "ui/serial_win_width";
constexpr const char *kKeySerialWinHeight = "ui/serial_win_height";
constexpr const char *kKeyWindowWidth = "ui/window_width";
constexpr const char *kKeyWindowHeight = "ui/window_height";
constexpr const char *kKeyWindowMax = "ui/window_maximized";
constexpr const char *kKeyGithubRepo = "upgrade/github_repo";
constexpr const char *kKeyGithubMirror = "upgrade/github_mirror_prefix";
constexpr const char *kKeyProxyUrl = "upgrade/proxy_url";
constexpr const char *kKeySerialBaud = "serial/baud_rate";
constexpr const char *kKeySerialMode = "serial/display_mode";
constexpr const char *kKeySerialEncoding = "serial/encoding";
constexpr const char *kKeySerialTimestamps = "serial/show_timestamps";
constexpr const char *kKeySerialShowTx = "serial/show_tx";
constexpr const char *kKeyDesktopRepo = "upgrade/desktop_github_repo";
constexpr const char *kKeyIsd2360Enabled = "hidden/isd2360Enabled";
} // namespace

AppConfig &AppConfig::instance()
{
    static AppConfig inst;
    return inst;
}

AppConfig::AppConfig(QObject *parent)
    : QObject(parent)
{
}

ThemeMode AppConfig::theme() const
{
    QSettings settings;
    const QString val = settings.value(kKeyTheme, QStringLiteral("light")).toString();
    return (val == QStringLiteral("dark")) ? ThemeMode::Dark : ThemeMode::Light;
}

void AppConfig::setTheme(ThemeMode theme)
{
    if (this->theme() == theme)
    {
        return;
    }
    QSettings settings;
    settings.setValue(kKeyTheme, theme == ThemeMode::Dark ? QStringLiteral("dark")
                                                          : QStringLiteral("light"));
    emit themeChanged(theme);
}

Language AppConfig::language() const
{
    QSettings settings;
    const QString val = settings.value(kKeyLanguage, QStringLiteral("zh_CN")).toString();
    return (val == QStringLiteral("en_US")) ? Language::EnUs : Language::ZhCn;
}

void AppConfig::setLanguage(Language language)
{
    if (this->language() == language)
    {
        return;
    }
    QSettings settings;
    settings.setValue(kKeyLanguage, language == Language::EnUs ? QStringLiteral("en_US")
                                                               : QStringLiteral("zh_CN"));
    emit languageChanged(language);
}

bool AppConfig::serialFloating() const
{
    QSettings settings;
    return settings.value(kKeySerialFloating, false).toBool();
}

void AppConfig::setSerialFloating(bool floating)
{
    if (this->serialFloating() == floating)
    {
        return;
    }
    QSettings settings;
    settings.setValue(kKeySerialFloating, floating);
    emit serialFloatingChanged(floating);
}

QSize AppConfig::serialWindowSize() const
{
    QSettings settings;
    const int w = qMax(640, settings.value(kKeySerialWinWidth, 920).toInt());
    const int h = qMax(420, settings.value(kKeySerialWinHeight, 620).toInt());
    return QSize(w, h);
}

void AppConfig::setSerialWindowSize(const QSize &size)
{
    QSettings settings;
    settings.setValue(kKeySerialWinWidth, qMax(640, size.width()));
    settings.setValue(kKeySerialWinHeight, qMax(420, size.height()));
}

QSize AppConfig::windowSize() const
{
    QSettings settings;
    const int w = qMax(960, settings.value(kKeyWindowWidth, 1280).toInt());
    const int h = qMax(640, settings.value(kKeyWindowHeight, 800).toInt());
    return QSize(w, h);
}

void AppConfig::setWindowSize(const QSize &size)
{
    QSettings settings;
    settings.setValue(kKeyWindowWidth, qMax(960, size.width()));
    settings.setValue(kKeyWindowHeight, qMax(640, size.height()));
}

bool AppConfig::windowMaximized() const
{
    QSettings settings;
    return settings.value(kKeyWindowMax, false).toBool();
}

void AppConfig::setWindowMaximized(bool maximized)
{
    QSettings settings;
    settings.setValue(kKeyWindowMax, maximized);
}

QString AppConfig::githubRepo() const
{
    QSettings settings;
    const QString repo =
        settings.value(kKeyGithubRepo, QString::fromLatin1(ProtocolConstants::kDefaultGithubRepo))
            .toString()
            .trimmed();
    return repo.isEmpty() ? QString::fromLatin1(ProtocolConstants::kDefaultGithubRepo) : repo;
}

void AppConfig::setGithubRepo(const QString &repo)
{
    QSettings settings;
    const QString cleaned = repo.trimmed();
    settings.setValue(
        kKeyGithubRepo,
        cleaned.isEmpty() ? QString::fromLatin1(ProtocolConstants::kDefaultGithubRepo) : cleaned);
    emit networkSettingsChanged();
}

QString AppConfig::githubMirrorPrefix() const
{
    QSettings settings;
    return settings.value(kKeyGithubMirror, QString()).toString().trimmed();
}

void AppConfig::setGithubMirrorPrefix(const QString &prefix)
{
    QSettings settings;
    settings.setValue(kKeyGithubMirror, prefix.trimmed());
    emit networkSettingsChanged();
}

QString AppConfig::proxyUrl() const
{
    QSettings settings;
    return settings.value(kKeyProxyUrl, QString()).toString().trimmed();
}

void AppConfig::setProxyUrl(const QString &proxyUrl)
{
    QSettings settings;
    settings.setValue(kKeyProxyUrl, proxyUrl.trimmed());
    emit networkSettingsChanged();
}

qint32 AppConfig::serialBaudRate() const
{
    QSettings settings;
    return qMax<qint32>(300, settings.value(kKeySerialBaud, 115200).toInt());
}

void AppConfig::setSerialBaudRate(qint32 baud)
{
    QSettings settings;
    settings.setValue(kKeySerialBaud, qMax<qint32>(300, baud));
}

int AppConfig::serialDisplayMode() const
{
    QSettings settings;
    return qBound(0, settings.value(kKeySerialMode, 0).toInt(), 1);
}

void AppConfig::setSerialDisplayMode(int mode)
{
    QSettings settings;
    settings.setValue(kKeySerialMode, qBound(0, mode, 1));
}

int AppConfig::serialEncoding() const
{
    QSettings settings;
    return qBound(0, settings.value(kKeySerialEncoding, 0).toInt(), 3);
}

void AppConfig::setSerialEncoding(int encoding)
{
    QSettings settings;
    settings.setValue(kKeySerialEncoding, qBound(0, encoding, 3));
}

bool AppConfig::serialTimestamps() const
{
    QSettings settings;
    return settings.value(kKeySerialTimestamps, true).toBool();
}

void AppConfig::setSerialTimestamps(bool show)
{
    QSettings settings;
    settings.setValue(kKeySerialTimestamps, show);
}

bool AppConfig::serialShowTx() const
{
    QSettings settings;
    return settings.value(kKeySerialShowTx, true).toBool();
}

void AppConfig::setSerialShowTx(bool show)
{
    QSettings settings;
    settings.setValue(kKeySerialShowTx, show);
}

QString AppConfig::desktopGithubRepo() const
{
    QSettings settings;
    const QString repo =
        settings
            .value(kKeyDesktopRepo, QString::fromLatin1(ProtocolConstants::kDefaultDesktopGithubRepo))
            .toString()
            .trimmed();
    return repo.isEmpty() ? QString::fromLatin1(ProtocolConstants::kDefaultDesktopGithubRepo) : repo;
}

void AppConfig::setDesktopGithubRepo(const QString &repo)
{
    QSettings settings;
    const QString cleaned = repo.trimmed();
    settings.setValue(
        kKeyDesktopRepo,
        cleaned.isEmpty() ? QString::fromLatin1(ProtocolConstants::kDefaultDesktopGithubRepo) : cleaned);
    emit networkSettingsChanged();
}

bool AppConfig::isd2360Enabled() const
{
    QSettings settings;
    return settings.value(kKeyIsd2360Enabled, false).toBool();
}

void AppConfig::setIsd2360Enabled(bool enabled)
{
    if (this->isd2360Enabled() == enabled)
    {
        return;
    }
    QSettings settings;
    settings.setValue(kKeyIsd2360Enabled, enabled);
    emit isd2360EnabledChanged(enabled);
}

} // namespace CherryLink
