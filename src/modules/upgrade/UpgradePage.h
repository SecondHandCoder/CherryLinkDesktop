#pragma once

#include "core/HardwareTypes.h"
#include "modules/upgrade/GithubReleaseClient.h"
#include "protocol/FirmwareImage.h"
#include "transport/UsbDeviceInfo.h"

#include <QWidget>

class QGroupBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QProgressBar;
class QPushButton;
class QTabWidget;

namespace CherryLink
{
class StatusBadge;

/**
 * @brief 模块 4：升级中心（下位机固件升级 + 上位机软件自更新双页签）
 */
class UpgradePage final : public QWidget
{
    Q_OBJECT

public:
    explicit UpgradePage(QWidget *parent = nullptr);

protected:
    void changeEvent(QEvent *event) override;

private:
    void retranslateUi();
    void updateUiStates();
    void updateAppUiStates();
    void onBrowseLocalFile();
    void onStartLocalUpgrade();
    void onCheckUpdates();
    void onOnlineUpgrade();
    void onCheckAppUpdates();
    void onStartAppUpdate();
    void onCancelAppDownload();
    void onOpenAppReleasePage();

    GithubReleaseClient *m_githubClient = nullptr;
    GithubReleaseInfo m_latestRelease;
    FirmwareImage m_localImage;

    GithubReleaseClient *m_desktopGithubClient = nullptr;
    GithubReleaseInfo m_latestAppRelease;
    bool m_appIsDownloading = false;

    DeviceState m_deviceState = DeviceState::Disconnected;
    DeviceIdentity m_identity;
    bool m_isUpgrading = false;
    bool m_isDownloading = false;
    bool m_cancelAllowed = false;

    QLabel *m_titleLabel = nullptr;
    QLabel *m_subtitleLabel = nullptr;
    QTabWidget *m_tabWidget = nullptr;

    // Tab 0: Hardware Firmware
    QWidget *m_fwTab = nullptr;
    QGroupBox *m_versionGroup = nullptr;
    QLabel *m_currentVerTitle = nullptr;
    QLabel *m_currentVerValue = nullptr;
    QLabel *m_deviceUidLabel = nullptr;
    QLabel *m_latestVerTitle = nullptr;
    QLabel *m_latestVerValue = nullptr;
    StatusBadge *m_updateBadge = nullptr;
    QPushButton *m_checkBtn = nullptr;
    QPushButton *m_onlineUpgradeBtn = nullptr;

    QGroupBox *m_localGroup = nullptr;
    QLineEdit *m_localPathEdit = nullptr;
    QPushButton *m_browseBtn = nullptr;
    QPushButton *m_localUpgradeBtn = nullptr;
    QPushButton *m_safeAbortBtn = nullptr;
    QLabel *m_localSummaryLabel = nullptr;
    QProgressBar *m_progressBar = nullptr;
    QLabel *m_stageLabel = nullptr;

    QGroupBox *m_notesGroup = nullptr;
    QPlainTextEdit *m_notesEdit = nullptr;

    // Tab 1: Desktop Software Self-Update
    QWidget *m_appTab = nullptr;
    QGroupBox *m_appVersionGroup = nullptr;
    QLabel *m_appCurrentVerTitle = nullptr;
    QLabel *m_appCurrentVerValue = nullptr;
    QLabel *m_appLatestVerTitle = nullptr;
    QLabel *m_appLatestVerValue = nullptr;
    StatusBadge *m_appUpdateBadge = nullptr;
    QLabel *m_appHintLabel = nullptr;
    QPushButton *m_appCheckBtn = nullptr;
    QPushButton *m_appDownloadBtn = nullptr;
    QPushButton *m_appCancelBtn = nullptr;
    QPushButton *m_appOpenReleaseBtn = nullptr;

    QGroupBox *m_appProgressGroup = nullptr;
    QProgressBar *m_appProgressBar = nullptr;
    QLabel *m_appStageLabel = nullptr;

    QGroupBox *m_appNotesGroup = nullptr;
    QPlainTextEdit *m_appNotesEdit = nullptr;
};

} // namespace CherryLink
