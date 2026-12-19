#include "core/AppConfig.h"

#include <QDir>
#include <QFileInfo>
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
constexpr int kMaxRecentFiles = 8;

QString cleanDirKey(const QString &category)
{
    return QStringLiteral("dirs/") + category.trimmed();
}

QString cleanRecentKey(const QString &category)
{
    return QStringLiteral("recent/") + category.trimmed();
}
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
    return qBound(0, settings.value(kKeySerialMode, 0).toInt(), 2);
}

void AppConfig::setSerialDisplayMode(int mode)
{
    QSettings settings;
    settings.setValue(kKeySerialMode, qBound(0, mode, 2));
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

QString AppConfig::lastDir(const QString &category) const
{
    QSettings settings;
    const QString catDir = settings.value(cleanDirKey(category)).toString().trimmed();
    if (!catDir.isEmpty() && QDir(catDir).exists())
    {
        return catDir;
    }
    const QString globalDir = settings.value(QStringLiteral("dirs/global")).toString().trimmed();
    if (!globalDir.isEmpty() && QDir(globalDir).exists())
    {
        return globalDir;
    }
    return QString();
}

void AppConfig::setLastDirFromFile(const QString &category, const QString &filePath)
{
    const QString trimmed = filePath.trimmed();
    if (trimmed.isEmpty())
    {
        return;
    }
    const QFileInfo fi(trimmed);
    const QString dir = fi.isDir() ? fi.absoluteFilePath() : fi.absolutePath();
    if (dir.isEmpty())
    {
        return;
    }
    QSettings settings;
    settings.setValue(cleanDirKey(category), dir);
    settings.setValue(QStringLiteral("dirs/global"), dir);
}

QStringList AppConfig::recentFiles(const QString &category) const
{
    QSettings settings;
    QStringList list = settings.value(cleanRecentKey(category)).toStringList();
    if (list.size() > kMaxRecentFiles)
    {
        list = list.mid(0, kMaxRecentFiles);
    }
    return list;
}

void AppConfig::addRecentFile(const QString &category, const QString &filePath)
{
    const QString trimmed = filePath.trimmed();
    if (trimmed.isEmpty())
    {
        return;
    }
    const QString normalized = QDir::cleanPath(QFileInfo(trimmed).absoluteFilePath());
    if (normalized.isEmpty())
    {
        return;
    }

    QSettings settings;
    const QString key = cleanRecentKey(category);
    QStringList list = settings.value(key).toStringList();
    for (int i = list.size() - 1; i >= 0; --i)
    {
        if (list.at(i).compare(normalized, Qt::CaseInsensitive) == 0)
        {
            list.removeAt(i);
        }
    }
    list.prepend(normalized);
    while (list.size() > kMaxRecentFiles)
    {
        list.removeLast();
    }
    settings.setValue(key, list);
}

void AppConfig::clearRecentFiles(const QString &category)
{
    QSettings settings;
    settings.remove(cleanRecentKey(category));
}

int AppConfig::dapInterface() const
{
    QSettings settings;
    return settings.value(QStringLiteral("dap/interface"), 0).toInt();
}

void AppConfig::setDapInterface(int iface)
{
    QSettings settings;
    settings.setValue(QStringLiteral("dap/interface"), iface);
}

quint32 AppConfig::dapClockKhz() const
{
    QSettings settings;
    return qMax<quint32>(10U, settings.value(QStringLiteral("dap/clock_khz"), 4500U).toUInt());
}

void AppConfig::setDapClockKhz(quint32 khz)
{
    QSettings settings;
    settings.setValue(QStringLiteral("dap/clock_khz"), qMax<quint32>(10U, khz));
}

int AppConfig::dapResetMode() const
{
    QSettings settings;
    return qBound(0, settings.value(QStringLiteral("dap/reset_mode"), 0).toInt(), 3);
}

void AppConfig::setDapResetMode(int mode)
{
    QSettings settings;
    settings.setValue(QStringLiteral("dap/reset_mode"), qBound(0, mode, 3));
}

int AppConfig::dapEraseMode() const
{
    QSettings settings;
    return qBound(0, settings.value(QStringLiteral("dap/erase_mode"), 0).toInt(), 1);
}

void AppConfig::setDapEraseMode(int mode)
{
    QSettings settings;
    settings.setValue(QStringLiteral("dap/erase_mode"), qBound(0, mode, 1));
}

bool AppConfig::dapVerifyAfter() const
{
    QSettings settings;
    return settings.value(QStringLiteral("dap/verify_after"), true).toBool();
}

void AppConfig::setDapVerifyAfter(bool verify)
{
    QSettings settings;
    settings.setValue(QStringLiteral("dap/verify_after"), verify);
}

bool AppConfig::dapResetAfter() const
{
    QSettings settings;
    return settings.value(QStringLiteral("dap/reset_after"), true).toBool();
}

void AppConfig::setDapResetAfter(bool reset)
{
    QSettings settings;
    settings.setValue(QStringLiteral("dap/reset_after"), reset);
}

QString AppConfig::dapLastTarget() const
{
    QSettings settings;
    return settings.value(QStringLiteral("dap/last_target")).toString().trimmed();
}

void AppConfig::setDapLastTarget(const QString &target)
{
    QSettings settings;
    settings.setValue(QStringLiteral("dap/last_target"), target.trimmed());
}

QString AppConfig::dapLastSearch() const
{
    QSettings settings;
    return settings.value(QStringLiteral("dap/last_search"), QStringLiteral("STM32F103"))
        .toString()
        .trimmed();
}

void AppConfig::setDapLastSearch(const QString &query)
{
    QSettings settings;
    settings.setValue(QStringLiteral("dap/last_search"), query.trimmed());
}

QString AppConfig::dapMultiFirmwareJson() const
{
    QSettings settings;
    return settings.value(QStringLiteral("dap/multi_firmware_json")).toString();
}

void AppConfig::setDapMultiFirmwareJson(const QString &json)
{
    QSettings settings;
    settings.setValue(QStringLiteral("dap/multi_firmware_json"), json);
}

int AppConfig::flashBusMode() const
{
    QSettings settings;
    return settings.value(QStringLiteral("flash/bus_mode"), 0).toInt();
}

void AppConfig::setFlashBusMode(int mode)
{
    QSettings settings;
    settings.setValue(QStringLiteral("flash/bus_mode"), mode);
}

quint32 AppConfig::flashSpiClockHz() const
{
    QSettings settings;
    return settings.value(QStringLiteral("flash/spi_clock_hz"), 9000000U).toUInt();
}

void AppConfig::setFlashSpiClockHz(quint32 hz)
{
    QSettings settings;
    settings.setValue(QStringLiteral("flash/spi_clock_hz"), hz);
}

quint32 AppConfig::flashI2cClockHz() const
{
    QSettings settings;
    return settings.value(QStringLiteral("flash/i2c_clock_hz"), 400000U).toUInt();
}

void AppConfig::setFlashI2cClockHz(quint32 hz)
{
    QSettings settings;
    settings.setValue(QStringLiteral("flash/i2c_clock_hz"), hz);
}

QString AppConfig::flashLastVendor() const
{
    QSettings settings;
    return settings.value(QStringLiteral("flash/last_vendor")).toString().trimmed();
}

void AppConfig::setFlashLastVendor(const QString &vendor)
{
    QSettings settings;
    settings.setValue(QStringLiteral("flash/last_vendor"), vendor.trimmed());
}

QString AppConfig::flashLastChip() const
{
    QSettings settings;
    return settings.value(QStringLiteral("flash/last_chip")).toString().trimmed();
}

void AppConfig::setFlashLastChip(const QString &chipName)
{
    QSettings settings;
    settings.setValue(QStringLiteral("flash/last_chip"), chipName.trimmed());
}

bool AppConfig::flashAutoErase() const
{
    QSettings settings;
    return settings.value(QStringLiteral("flash/auto_erase"), true).toBool();
}

void AppConfig::setFlashAutoErase(bool autoErase)
{
    QSettings settings;
    settings.setValue(QStringLiteral("flash/auto_erase"), autoErase);
}

quint32 AppConfig::isdSpiClockHz() const
{
    QSettings settings;
    return settings.value(QStringLiteral("isd2360/spi_clock_hz"), 2250000U).toUInt();
}

void AppConfig::setIsdSpiClockHz(quint32 hz)
{
    QSettings settings;
    settings.setValue(QStringLiteral("isd2360/spi_clock_hz"), hz);
}

bool AppConfig::isdFlowHardware() const
{
    QSettings settings;
    return settings.value(QStringLiteral("isd2360/flow_hardware"), true).toBool();
}

void AppConfig::setIsdFlowHardware(bool hw)
{
    QSettings settings;
    settings.setValue(QStringLiteral("isd2360/flow_hardware"), hw);
}

int AppConfig::isdByteDelayUs() const
{
    QSettings settings;
    return qBound(4, settings.value(QStringLiteral("isd2360/byte_delay_us"), 24).toInt(), 200);
}

void AppConfig::setIsdByteDelayUs(int us)
{
    QSettings settings;
    settings.setValue(QStringLiteral("isd2360/byte_delay_us"), qBound(4, us, 200));
}

quint32 AppConfig::isdCapacityBytes() const
{
    QSettings settings;
    return settings.value(QStringLiteral("isd2360/capacity_bytes"), 256U * 1024U).toUInt();
}

void AppConfig::setIsdCapacityBytes(quint32 bytes)
{
    QSettings settings;
    settings.setValue(QStringLiteral("isd2360/capacity_bytes"), bytes);
}

QString AppConfig::serialLastPort() const
{
    QSettings settings;
    return settings.value(QStringLiteral("serial/last_port")).toString().trimmed();
}

void AppConfig::setSerialLastPort(const QString &portName)
{
    QSettings settings;
    settings.setValue(QStringLiteral("serial/last_port"), portName.trimmed());
}

int AppConfig::serialFormatIndex() const
{
    QSettings settings;
    return settings.value(QStringLiteral("serial/format_index"), 0).toInt();
}

void AppConfig::setSerialFormatIndex(int idx)
{
    QSettings settings;
    settings.setValue(QStringLiteral("serial/format_index"), idx);
}

int AppConfig::serialLineEnding() const
{
    QSettings settings;
    return qBound(0, settings.value(QStringLiteral("serial/line_ending"), 0).toInt(), 3);
}

void AppConfig::setSerialLineEnding(int ending)
{
    QSettings settings;
    settings.setValue(QStringLiteral("serial/line_ending"), qBound(0, ending, 3));
}

bool AppConfig::serialHexSend() const
{
    QSettings settings;
    return settings.value(QStringLiteral("serial/hex_send"), false).toBool();
}

void AppConfig::setSerialHexSend(bool hex)
{
    QSettings settings;
    settings.setValue(QStringLiteral("serial/hex_send"), hex);
}

int AppConfig::serialChecksumMode() const
{
    QSettings settings;
    return qBound(0, settings.value(QStringLiteral("serial/checksum_mode"), 0).toInt(), 4);
}

void AppConfig::setSerialChecksumMode(int mode)
{
    QSettings settings;
    settings.setValue(QStringLiteral("serial/checksum_mode"), qBound(0, mode, 4));
}

int AppConfig::serialWaveformProtocol() const
{
    QSettings settings;
    return qBound(0, settings.value(QStringLiteral("serial/waveform_protocol"), 0).toInt(), 1);
}

void AppConfig::setSerialWaveformProtocol(int proto)
{
    QSettings settings;
    settings.setValue(QStringLiteral("serial/waveform_protocol"), qBound(0, proto, 1));
}

int AppConfig::serialWaveformWindow() const
{
    QSettings settings;
    return settings.value(QStringLiteral("serial/waveform_window"), 1000).toInt();
}

void AppConfig::setSerialWaveformWindow(int window)
{
    QSettings settings;
    settings.setValue(QStringLiteral("serial/waveform_window"), window);
}

} // namespace CherryLink
