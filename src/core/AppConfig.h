#pragma once

#include "core/HardwareTypes.h"

#include <QObject>
#include <QSize>
#include <QString>
#include <QStringList>

namespace CherryLink
{

/**
 * @brief 全局持久化配置管理器（基于 QSettings）
 */
class AppConfig final : public QObject
{
    Q_OBJECT

public:
    static AppConfig &instance();

    ThemeMode theme() const;
    void setTheme(ThemeMode theme);

    Language language() const;
    void setLanguage(Language language);

    bool serialFloating() const;
    void setSerialFloating(bool floating);

    QSize serialWindowSize() const;
    void setSerialWindowSize(const QSize &size);

    QSize windowSize() const;
    void setWindowSize(const QSize &size);

    bool windowMaximized() const;
    void setWindowMaximized(bool maximized);

    QString githubRepo() const;
    void setGithubRepo(const QString &repo);

    QString githubMirrorPrefix() const;
    void setGithubMirrorPrefix(const QString &prefix);

    QString proxyUrl() const;
    void setProxyUrl(const QString &proxyUrl);

    qint32 serialBaudRate() const;
    void setSerialBaudRate(qint32 baud);

    int serialDisplayMode() const;
    void setSerialDisplayMode(int mode);

    int serialEncoding() const;
    void setSerialEncoding(int encoding);

    bool serialTimestamps() const;
    void setSerialTimestamps(bool show);

    bool serialShowTx() const;
    void setSerialShowTx(bool show);

    QString desktopGithubRepo() const;
    void setDesktopGithubRepo(const QString &repo);

    bool isd2360Enabled() const;
    void setIsd2360Enabled(bool enabled);

    // 全局目录与最近文件记忆
    QString lastDir(const QString &category) const;
    void setLastDirFromFile(const QString &category, const QString &filePath);
    QStringList recentFiles(const QString &category) const;
    void addRecentFile(const QString &category, const QString &filePath);
    void clearRecentFiles(const QString &category);

    // DAP 配置记忆
    int dapInterface() const;
    void setDapInterface(int iface);
    quint32 dapClockKhz() const;
    void setDapClockKhz(quint32 khz);
    int dapResetMode() const;
    void setDapResetMode(int mode);
    int dapEraseMode() const;
    void setDapEraseMode(int mode);
    bool dapVerifyAfter() const;
    void setDapVerifyAfter(bool verify);
    bool dapResetAfter() const;
    void setDapResetAfter(bool reset);
    QString dapLastTarget() const;
    void setDapLastTarget(const QString &target);
    QString dapLastSearch() const;
    void setDapLastSearch(const QString &query);
    QString dapMultiFirmwareJson() const;
    void setDapMultiFirmwareJson(const QString &json);

    // Flash / EEPROM 配置记忆
    int flashBusMode() const;
    void setFlashBusMode(int mode);
    quint32 flashSpiClockHz() const;
    void setFlashSpiClockHz(quint32 hz);
    quint32 flashI2cClockHz() const;
    void setFlashI2cClockHz(quint32 hz);
    QString flashLastVendor() const;
    void setFlashLastVendor(const QString &vendor);
    QString flashLastChip() const;
    void setFlashLastChip(const QString &chipName);
    bool flashAutoErase() const;
    void setFlashAutoErase(bool autoErase);

    // ISD2360 配置记忆
    quint32 isdSpiClockHz() const;
    void setIsdSpiClockHz(quint32 hz);
    bool isdFlowHardware() const;
    void setIsdFlowHardware(bool hw);
    int isdByteDelayUs() const;
    void setIsdByteDelayUs(int us);
    quint32 isdCapacityBytes() const;
    void setIsdCapacityBytes(quint32 bytes);

    // Serial 补全配置记忆
    QString serialLastPort() const;
    void setSerialLastPort(const QString &portName);
    int serialFormatIndex() const;
    void setSerialFormatIndex(int idx);
    int serialLineEnding() const;
    void setSerialLineEnding(int ending);
    bool serialHexSend() const;
    void setSerialHexSend(bool hex);
    int serialChecksumMode() const;
    void setSerialChecksumMode(int mode);
    int serialWaveformProtocol() const;
    void setSerialWaveformProtocol(int proto);
    int serialWaveformWindow() const;
    void setSerialWaveformWindow(int window);

signals:
    void themeChanged(CherryLink::ThemeMode theme);
    void languageChanged(CherryLink::Language language);
    void serialFloatingChanged(bool floating);
    void networkSettingsChanged();
    void isd2360EnabledChanged(bool enabled);

private:
    explicit AppConfig(QObject *parent = nullptr);
    ~AppConfig() override = default;

    Q_DISABLE_COPY_MOVE(AppConfig)
};

} // namespace CherryLink
