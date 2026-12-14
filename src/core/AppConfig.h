#pragma once

#include "core/HardwareTypes.h"

#include <QObject>
#include <QSize>
#include <QString>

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
