#include "modules/upgrade/UpgradePage.h"

#include "core/AppConfig.h"
#include "core/DeviceManager.h"
#include "modules/upgrade/AppSelfUpdater.h"
#include "widgets/StatusBadge.h"

#include <QCoreApplication>
#include <QDesktopServices>
#include <QEvent>
#include <QFileDialog>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QTabWidget>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

namespace CherryLink
{

UpgradePage::UpgradePage(QWidget *parent)
    : QWidget(parent)
{
    m_githubClient = new GithubReleaseClient(this);
    m_desktopGithubClient = new GithubReleaseClient(this);

    auto *rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(16, 16, 16, 16);
    rootLayout->setSpacing(12);

    m_titleLabel = new QLabel(this);
    m_titleLabel->setObjectName(QStringLiteral("PageTitle"));
    m_subtitleLabel = new QLabel(this);
    m_subtitleLabel->setObjectName(QStringLiteral("PageSubtitle"));
    rootLayout->addWidget(m_titleLabel);
    rootLayout->addWidget(m_subtitleLabel);

    m_tabWidget = new QTabWidget(this);
    rootLayout->addWidget(m_tabWidget, 1);

    // =========================================================================
    // Tab 0: Hardware Firmware Upgrade
    // =========================================================================
    m_fwTab = new QWidget(m_tabWidget);
    auto *fwLayout = new QVBoxLayout(m_fwTab);
    fwLayout->setContentsMargins(8, 12, 8, 8);
    fwLayout->setSpacing(12);

    m_versionGroup = new QGroupBox(m_fwTab);
    auto *verLayout = new QGridLayout(m_versionGroup);
    verLayout->setHorizontalSpacing(14);
    verLayout->setVerticalSpacing(8);

    m_currentVerTitle = new QLabel(m_versionGroup);
    m_currentVerTitle->setObjectName(QStringLiteral("MutedLabel"));
    m_currentVerValue = new QLabel(m_versionGroup);
    m_currentVerValue->setStyleSheet(QStringLiteral("font-weight: 600; font-size: 13px;"));

    m_deviceUidLabel = new QLabel(m_versionGroup);
    m_deviceUidLabel->setObjectName(QStringLiteral("MutedLabel"));

    m_latestVerTitle = new QLabel(m_versionGroup);
    m_latestVerTitle->setObjectName(QStringLiteral("MutedLabel"));
    m_latestVerValue = new QLabel(m_versionGroup);
    m_latestVerValue->setStyleSheet(QStringLiteral("font-weight: 600; font-size: 13px;"));

    m_updateBadge = new StatusBadge(m_versionGroup);

    m_checkBtn = new QPushButton(m_versionGroup);
    m_onlineUpgradeBtn = new QPushButton(m_versionGroup);
    m_onlineUpgradeBtn->setProperty("variant", QStringLiteral("primary"));
    m_onlineUpgradeBtn->setEnabled(false);

    auto *curRow = new QHBoxLayout();
    curRow->setSpacing(10);
    curRow->addWidget(m_currentVerValue);
    curRow->addWidget(m_deviceUidLabel);
    curRow->addStretch(1);

    auto *latRow = new QHBoxLayout();
    latRow->setSpacing(10);
    latRow->addWidget(m_latestVerValue);
    latRow->addWidget(m_updateBadge);
    latRow->addStretch(1);

    verLayout->addWidget(m_currentVerTitle, 0, 0);
    verLayout->addLayout(curRow, 0, 1);
    verLayout->addWidget(m_latestVerTitle, 1, 0);
    verLayout->addLayout(latRow, 1, 1);
    verLayout->setColumnStretch(1, 1);

    auto *verBtns = new QHBoxLayout();
    verBtns->setSpacing(8);
    verBtns->addWidget(m_checkBtn);
    verBtns->addWidget(m_onlineUpgradeBtn);
    verLayout->addLayout(verBtns, 0, 2, 2, 1, Qt::AlignVCenter);
    fwLayout->addWidget(m_versionGroup);

    m_localGroup = new QGroupBox(m_fwTab);
    auto *localLayout = new QVBoxLayout(m_localGroup);
    localLayout->setSpacing(8);

    auto *fileRow = new QHBoxLayout();
    fileRow->setSpacing(8);
    m_localPathEdit = new QLineEdit(m_localGroup);
    m_localPathEdit->setReadOnly(true);
    m_browseBtn = new QPushButton(m_localGroup);
    m_localUpgradeBtn = new QPushButton(m_localGroup);
    m_localUpgradeBtn->setProperty("variant", QStringLiteral("primary"));
    m_safeAbortBtn = new QPushButton(m_localGroup);
    m_safeAbortBtn->setProperty("variant", QStringLiteral("danger"));
    m_safeAbortBtn->setEnabled(false);

    fileRow->addWidget(m_localPathEdit, 1);
    fileRow->addWidget(m_browseBtn);
    fileRow->addWidget(m_localUpgradeBtn);
    fileRow->addWidget(m_safeAbortBtn);
    localLayout->addLayout(fileRow);

    m_localSummaryLabel = new QLabel(m_localGroup);
    m_localSummaryLabel->setObjectName(QStringLiteral("MutedLabel"));
    localLayout->addWidget(m_localSummaryLabel);

    m_progressBar = new QProgressBar(m_localGroup);
    m_progressBar->setRange(0, 100);
    m_progressBar->setValue(0);
    localLayout->addWidget(m_progressBar);

    m_stageLabel = new QLabel(m_localGroup);
    m_stageLabel->setObjectName(QStringLiteral("MutedLabel"));
    localLayout->addWidget(m_stageLabel);
    fwLayout->addWidget(m_localGroup);

    m_notesGroup = new QGroupBox(m_fwTab);
    auto *notesLayout = new QVBoxLayout(m_notesGroup);
    m_notesEdit = new QPlainTextEdit(m_notesGroup);
    m_notesEdit->setReadOnly(true);
    notesLayout->addWidget(m_notesEdit);
    fwLayout->addWidget(m_notesGroup, 1);

    m_tabWidget->addTab(m_fwTab, QString());

    // =========================================================================
    // Tab 1: Desktop Software Self-Update
    // =========================================================================
    m_appTab = new QWidget(m_tabWidget);
    auto *appLayout = new QVBoxLayout(m_appTab);
    appLayout->setContentsMargins(8, 12, 8, 8);
    appLayout->setSpacing(12);

    m_appVersionGroup = new QGroupBox(m_appTab);
    auto *appVerLayout = new QGridLayout(m_appVersionGroup);
    appVerLayout->setHorizontalSpacing(14);
    appVerLayout->setVerticalSpacing(8);

    m_appCurrentVerTitle = new QLabel(m_appVersionGroup);
    m_appCurrentVerTitle->setObjectName(QStringLiteral("MutedLabel"));
    m_appCurrentVerValue = new QLabel(m_appVersionGroup);
    m_appCurrentVerValue->setStyleSheet(QStringLiteral("font-weight: 600; font-size: 13px;"));

    m_appLatestVerTitle = new QLabel(m_appVersionGroup);
    m_appLatestVerTitle->setObjectName(QStringLiteral("MutedLabel"));
    m_appLatestVerValue = new QLabel(m_appVersionGroup);
    m_appLatestVerValue->setStyleSheet(QStringLiteral("font-weight: 600; font-size: 13px;"));

    m_appUpdateBadge = new StatusBadge(m_appVersionGroup);

    m_appCheckBtn = new QPushButton(m_appVersionGroup);
    m_appDownloadBtn = new QPushButton(m_appVersionGroup);
    m_appDownloadBtn->setProperty("variant", QStringLiteral("primary"));
    m_appDownloadBtn->setEnabled(false);
    m_appCancelBtn = new QPushButton(m_appVersionGroup);
    m_appCancelBtn->setEnabled(false);
    m_appOpenReleaseBtn = new QPushButton(m_appVersionGroup);

    auto *appLatRow = new QHBoxLayout();
    appLatRow->setSpacing(10);
    appLatRow->addWidget(m_appLatestVerValue);
    appLatRow->addWidget(m_appUpdateBadge);
    appLatRow->addStretch(1);

    appVerLayout->addWidget(m_appCurrentVerTitle, 0, 0);
    appVerLayout->addWidget(m_appCurrentVerValue, 0, 1);
    appVerLayout->addWidget(m_appLatestVerTitle, 1, 0);
    appVerLayout->addLayout(appLatRow, 1, 1);
    appVerLayout->setColumnStretch(1, 1);

    auto *appBtns = new QHBoxLayout();
    appBtns->setSpacing(8);
    appBtns->addWidget(m_appCheckBtn);
    appBtns->addWidget(m_appDownloadBtn);
    appBtns->addWidget(m_appCancelBtn);
    appBtns->addWidget(m_appOpenReleaseBtn);
    appVerLayout->addLayout(appBtns, 0, 2, 2, 1, Qt::AlignVCenter);

    m_appHintLabel = new QLabel(m_appVersionGroup);
    m_appHintLabel->setObjectName(QStringLiteral("MutedLabel"));
    m_appHintLabel->setWordWrap(true);
    appVerLayout->addWidget(m_appHintLabel, 2, 0, 1, 3);

    appLayout->addWidget(m_appVersionGroup);

    m_appProgressGroup = new QGroupBox(m_appTab);
    auto *appProgLayout = new QVBoxLayout(m_appProgressGroup);
    appProgLayout->setSpacing(8);
    m_appProgressBar = new QProgressBar(m_appProgressGroup);
    m_appProgressBar->setRange(0, 100);
    m_appProgressBar->setValue(0);
    m_appStageLabel = new QLabel(m_appProgressGroup);
    m_appStageLabel->setObjectName(QStringLiteral("MutedLabel"));
    appProgLayout->addWidget(m_appProgressBar);
    appProgLayout->addWidget(m_appStageLabel);
    appLayout->addWidget(m_appProgressGroup);

    m_appNotesGroup = new QGroupBox(m_appTab);
    auto *appNotesLayout = new QVBoxLayout(m_appNotesGroup);
    m_appNotesEdit = new QPlainTextEdit(m_appNotesGroup);
    m_appNotesEdit->setReadOnly(true);
    appNotesLayout->addWidget(m_appNotesEdit);
    appLayout->addWidget(m_appNotesGroup, 1);

    m_tabWidget->addTab(m_appTab, QString());

    // =========================================================================
    // Signals: Hardware Firmware
    // =========================================================================
    connect(m_checkBtn, &QPushButton::clicked, this, &UpgradePage::onCheckUpdates);
    connect(m_onlineUpgradeBtn, &QPushButton::clicked, this, &UpgradePage::onOnlineUpgrade);
    connect(m_browseBtn, &QPushButton::clicked, this, &UpgradePage::onBrowseLocalFile);
    connect(m_localUpgradeBtn, &QPushButton::clicked, this, &UpgradePage::onStartLocalUpgrade);
    connect(m_safeAbortBtn, &QPushButton::clicked, this, []() {
        DeviceManager::instance().requestSafeAbortBootloader();
    });

    auto &dm = DeviceManager::instance();
    connect(&dm, &DeviceManager::stateChanged, this, [this](DeviceState st, PinoutMode) {
        m_deviceState = st;
        if (st == DeviceState::UpgradeMode && !m_isUpgrading)
        {
            m_cancelAllowed = true;
            m_stageLabel->setText(
                tr("Device is in Bootloader recovery mode. Ready to flash or exit safely."));
        }
        updateUiStates();
    });
    connect(&dm, &DeviceManager::deviceIdentityChanged, this, [this](const DeviceIdentity &id) {
        m_identity = id;
        updateUiStates();
    });
    connect(&dm, &DeviceManager::upgradeStageChanged, this, [this](const QString &stage) {
        m_stageLabel->setText(stage);
    });
    connect(&dm,
            &DeviceManager::upgradeProgressChanged,
            this,
            [this](int percent, quint32 curPage, quint32 totalPages) {
                m_progressBar->setValue(percent);
                m_stageLabel->setText(
                    tr("Flashing page %1 / %2 (%3%)").arg(curPage).arg(totalPages).arg(percent));
            });
    connect(&dm, &DeviceManager::upgradeCancelAllowedChanged, this, [this](bool allowed) {
        m_cancelAllowed = allowed;
        updateUiStates();
    });
    connect(&dm, &DeviceManager::upgradeFinished, this, [this](bool success, const QString &msg) {
        m_isUpgrading = false;
        m_cancelAllowed = (DeviceManager::instance().state() == DeviceState::UpgradeMode);
        m_stageLabel->setText(msg);
        if (!success)
        {
            QMessageBox::warning(this, tr("Firmware Upgrade"), msg);
        }
        else
        {
            m_progressBar->setValue(100);
        }
        updateUiStates();
    });

    connect(m_githubClient, &GithubReleaseClient::checkStarted, this, [this]() {
        m_checkBtn->setEnabled(false);
        m_latestVerValue->setText(tr("Checking..."));
        m_updateBadge->setStatus(StatusBadge::Tone::Neutral, tr("Checking"));
    });
    connect(m_githubClient,
            &GithubReleaseClient::latestReleaseReady,
            this,
            [this](const GithubReleaseInfo &info) {
                m_checkBtn->setEnabled(true);
                m_latestRelease = info;
                m_notesEdit->setPlainText(
                    info.releaseNotes.isEmpty() ? info.releaseName : info.releaseNotes);
                updateUiStates();
            });
    connect(m_githubClient, &GithubReleaseClient::checkFailed, this, [this](const QString &err) {
        m_checkBtn->setEnabled(true);
        m_latestVerValue->setText(tr("Check Failed"));
        const bool isRateLimited = err.contains(QStringLiteral("rate limit"), Qt::CaseInsensitive) ||
                                   err.contains(QStringLiteral("HTTP 403"), Qt::CaseInsensitive);
        m_updateBadge->setStatus(isRateLimited ? StatusBadge::Tone::Warning : StatusBadge::Tone::Danger,
                                 isRateLimited ? tr("API Rate Limited") : tr("Offline / Error"));
        m_stageLabel->setText(tr("GitHub check failed: %1").arg(err));
        updateUiStates();
    });

    connect(m_githubClient,
            &GithubReleaseClient::downloadProgress,
            this,
            [this](qint64 recv, qint64 total) {
                if (total > 0)
                {
                    const int pct = static_cast<int>((recv * 100LL) / total);
                    m_progressBar->setValue(pct);
                    m_stageLabel->setText(tr("Downloading firmware... %1%").arg(pct));
                }
            });
    connect(m_githubClient,
            &GithubReleaseClient::downloadCompleted,
            this,
            [this](const QByteArray &data, const QString &fileName) {
                m_isDownloading = false;
                FirmwareImage img;
                QString err;
                if (!FirmwareImage::loadFromBytes(data, fileName, img, &err))
                {
                    m_stageLabel->setText(err);
                    QMessageBox::warning(this, tr("Firmware Upgrade"), err);
                    updateUiStates();
                    return;
                }
                m_isUpgrading = true;
                m_progressBar->setValue(0);
                updateUiStates();
                DeviceManager::instance().startFirmwareUpgrade(img);
            });
    connect(m_githubClient, &GithubReleaseClient::downloadFailed, this, [this](const QString &err) {
        m_isDownloading = false;
        m_stageLabel->setText(tr("Download failed: %1").arg(err));
        QMessageBox::warning(this, tr("Firmware Upgrade"), tr("Download failed: %1").arg(err));
        updateUiStates();
    });

    // =========================================================================
    // Signals: Desktop Software Self-Update
    // =========================================================================
    connect(m_appCheckBtn, &QPushButton::clicked, this, &UpgradePage::onCheckAppUpdates);
    connect(m_appDownloadBtn, &QPushButton::clicked, this, &UpgradePage::onStartAppUpdate);
    connect(m_appCancelBtn, &QPushButton::clicked, this, &UpgradePage::onCancelAppDownload);
    connect(m_appOpenReleaseBtn, &QPushButton::clicked, this, &UpgradePage::onOpenAppReleasePage);

    connect(m_desktopGithubClient, &GithubReleaseClient::checkStarted, this, [this]() {
        m_appCheckBtn->setEnabled(false);
        m_appLatestVerValue->setText(tr("Checking..."));
        m_appUpdateBadge->setStatus(StatusBadge::Tone::Neutral, tr("Checking"));
    });
    connect(m_desktopGithubClient,
            &GithubReleaseClient::latestReleaseReady,
            this,
            [this](const GithubReleaseInfo &info) {
                m_appCheckBtn->setEnabled(true);
                m_latestAppRelease = info;
                m_appNotesEdit->setPlainText(
                    info.releaseNotes.isEmpty() ? info.releaseName : info.releaseNotes);
                if (!info.assetName.isEmpty())
                {
                    const double mb = static_cast<double>(info.assetSize) / (1024.0 * 1024.0);
                    m_appStageLabel->setText(
                        tr("Ready package: %1 (%2 MB)").arg(info.assetName).arg(mb, 0, 'f', 2));
                }
                else
                {
                    m_appStageLabel->setText(
                        tr("Release found (%1), no matching asset for this OS.").arg(info.tagName));
                }
                updateAppUiStates();
            });
    connect(m_desktopGithubClient,
            &GithubReleaseClient::checkFailed,
            this,
            [this](const QString &err) {
                m_appCheckBtn->setEnabled(true);
                m_appLatestVerValue->setText(tr("Check Failed"));
                const bool isRateLimited =
                    err.contains(QStringLiteral("rate limit"), Qt::CaseInsensitive) ||
                    err.contains(QStringLiteral("HTTP 403"), Qt::CaseInsensitive);
                m_appUpdateBadge->setStatus(
                    isRateLimited ? StatusBadge::Tone::Warning : StatusBadge::Tone::Danger,
                    isRateLimited ? tr("API Rate Limited") : tr("Offline / Error"));
                m_appStageLabel->setText(tr("GitHub check failed: %1").arg(err));
                updateAppUiStates();
            });

    connect(m_desktopGithubClient,
            &GithubReleaseClient::downloadProgress,
            this,
            [this](qint64 recv, qint64 total) {
                if (total > 0)
                {
                    const int pct = static_cast<int>((recv * 100LL) / total);
                    m_appProgressBar->setValue(pct);
                    const double recvMb = static_cast<double>(recv) / (1024.0 * 1024.0);
                    const double totalMb = static_cast<double>(total) / (1024.0 * 1024.0);
                    m_appStageLabel->setText(
                        tr("Downloading package... %1% (%2 / %3 MB)")
                            .arg(pct)
                            .arg(recvMb, 0, 'f', 2)
                            .arg(totalMb, 0, 'f', 2));
                }
            });
    connect(m_desktopGithubClient,
            &GithubReleaseClient::downloadCompleted,
            this,
            [this](const QByteArray &data, const QString &fileName) {
                m_appIsDownloading = false;
                m_appProgressBar->setValue(100);
                updateAppUiStates();

                QString err;
                if (!AppSelfUpdater::validateDownloadedPayload(fileName, data, &err))
                {
                    m_appStageLabel->setText(err);
                    QMessageBox::warning(this, tr("Desktop Update"), err);
                    return;
                }

                const double sizeMb = static_cast<double>(data.size()) / (1024.0 * 1024.0);
                const auto reply = QMessageBox::question(
                    this,
                    tr("Apply Incremental Update"),
                    tr("Downloaded %1 (%2 MB).\n\n"
                       "Close CherryLink Desktop now, incrementally replace the application "
                       "executable (preserving runtime libraries & databases), and relaunch?")
                        .arg(fileName)
                        .arg(sizeMb, 0, 'f', 2),
                    QMessageBox::Yes | QMessageBox::No,
                    QMessageBox::Yes);
                if (reply != QMessageBox::Yes)
                {
                    m_appStageLabel->setText(
                        tr("Download verified (%1). Cancelled launch by user.").arg(fileName));
                    return;
                }

                const auto stageRes = AppSelfUpdater::stageAndLaunchSelfUpdate(fileName, data);
                if (!stageRes.ok)
                {
                    m_appStageLabel->setText(stageRes.error);
                    QMessageBox::warning(this, tr("Desktop Update"), stageRes.error);
                    return;
                }

                m_appStageLabel->setText(tr("Launching updater and restarting..."));
                QCoreApplication::quit();
            });
    connect(m_desktopGithubClient,
            &GithubReleaseClient::downloadFailed,
            this,
            [this](const QString &err) {
                m_appIsDownloading = false;
                m_appStageLabel->setText(tr("Download failed: %1").arg(err));
                QMessageBox::warning(
                    this, tr("Desktop Update"), tr("Download failed: %1").arg(err));
                updateAppUiStates();
            });

    retranslateUi();
    updateUiStates();
    updateAppUiStates();

    // Auto check both firmware & desktop updates shortly after startup
    QTimer::singleShot(1200, this, &UpgradePage::onCheckUpdates);
    QTimer::singleShot(1500, this, &UpgradePage::onCheckAppUpdates);
}

void UpgradePage::changeEvent(QEvent *event)
{
    if (event && event->type() == QEvent::LanguageChange)
    {
        retranslateUi();
    }
    QWidget::changeEvent(event);
}

void UpgradePage::retranslateUi()
{
    m_titleLabel->setText(tr("Update Center"));
    m_subtitleLabel->setText(
        tr("Check GitHub Releases for hardware firmware (WinUSB Bootloader) and desktop self-updates"));

    m_tabWidget->setTabText(0, tr("Hardware Firmware"));
    m_tabWidget->setTabText(1, tr("Desktop Software"));

    m_versionGroup->setTitle(tr("Version Status"));
    m_currentVerTitle->setText(tr("Current Firmware:"));
    m_latestVerTitle->setText(tr("Latest Release:"));
    m_checkBtn->setText(tr("Check Updates"));
    m_onlineUpgradeBtn->setText(tr("Download & Upgrade"));

    m_localGroup->setTitle(tr("Local Firmware (.bin / .hex)"));
    m_localPathEdit->setPlaceholderText(
        tr("Select local firmware (supports CherryLinkBootApp*.bin/.hex auto-extraction)..."));
    m_browseBtn->setText(tr("Browse..."));
    m_localUpgradeBtn->setText(tr("Start Local Upgrade"));
    m_safeAbortBtn->setText(tr("Safe Abort (Pre-Erase)"));

    m_notesGroup->setTitle(tr("Release Notes"));
    if (m_notesEdit->toPlainText().isEmpty())
    {
        m_notesEdit->setPlaceholderText(
            tr("Click 'Check Updates' to query SecondHandCoder/CherryLink on GitHub."));
    }

    // Tab 1: Desktop Software
    m_appVersionGroup->setTitle(tr("Desktop Version Status"));
    m_appCurrentVerTitle->setText(tr("Current Version:"));
    m_appLatestVerTitle->setText(tr("Latest Release:"));
    m_appCheckBtn->setText(tr("Check App Updates"));
    m_appDownloadBtn->setText(tr("Download & Incremental Update"));
    m_appCancelBtn->setText(tr("Cancel Download"));
    m_appOpenReleaseBtn->setText(tr("Open Release Page"));
    m_appHintLabel->setText(
        tr("Incremental self-update downloads the latest executable/package from %1, "
           "keeps existing Qt6/libusb DLLs, dap-sidecar, databases and translations, "
           "backs up the old binary, replaces it after exit, and automatically relaunches.")
            .arg(AppConfig::instance().desktopGithubRepo()));

    m_appProgressGroup->setTitle(tr("Download & Update Progress"));
    m_appNotesGroup->setTitle(tr("Desktop Release Notes"));
    if (m_appNotesEdit->toPlainText().isEmpty())
    {
        m_appNotesEdit->setPlaceholderText(
            tr("Click 'Check App Updates' to inspect release notes and downloadable builds on GitHub."));
    }

    updateUiStates();
    updateAppUiStates();
}

void UpgradePage::updateUiStates()
{
    if (m_deviceState == DeviceState::Disconnected)
    {
        m_currentVerValue->setText(tr("Not Connected"));
        m_deviceUidLabel->clear();
    }
    else if (m_deviceState == DeviceState::UpgradeMode)
    {
        m_currentVerValue->setText(tr("Bootloader Mode"));
        m_deviceUidLabel->setText(
            m_identity.serialNumber.isEmpty()
                ? QString()
                : QStringLiteral("UID: %1").arg(m_identity.serialNumber));
    }
    else
    {
        const QString ver = m_identity.productFwVersion.isEmpty()
                                ? tr("Unknown (Legacy, DAP %1)").arg(m_identity.dapFwVersion)
                                : m_identity.productFwVersion;
        m_currentVerValue->setText(ver);
        m_deviceUidLabel->setText(
            m_identity.serialNumber.isEmpty()
                ? QString()
                : QStringLiteral("UID: %1  |  %2 B")
                      .arg(m_identity.serialNumber)
                      .arg(m_identity.packetSize));
    }

    if (!m_latestRelease.isValid())
    {
        if (m_latestVerValue->text().isEmpty())
        {
            m_latestVerValue->setText(tr("Not Checked"));
            m_updateBadge->setStatus(StatusBadge::Tone::Neutral, tr("Not Checked"));
        }
    }
    else
    {
        m_latestVerValue->setText(
            m_latestRelease.assetName.isEmpty()
                ? m_latestRelease.tagName
                : QStringLiteral("%1 (%2)").arg(m_latestRelease.tagName, m_latestRelease.assetName));

        const int remoteDate = FirmwareImage::parseVersionDate(m_latestRelease.tagName);
        const int localDate = FirmwareImage::parseVersionDate(m_identity.productFwVersion);

        if (m_deviceState == DeviceState::Disconnected)
        {
            m_updateBadge->setStatus(StatusBadge::Tone::Accent, m_latestRelease.tagName);
        }
        else if (localDate == 0 || (remoteDate > 0 && remoteDate > localDate))
        {
            m_updateBadge->setStatus(StatusBadge::Tone::Warning, tr("New Version Available"));
        }
        else
        {
            m_updateBadge->setStatus(StatusBadge::Tone::Success, tr("Up to Date"));
        }
    }

    if (m_localImage.isValid())
    {
        const double kb = static_cast<double>(m_localImage.rawAppBytes.size()) / 1024.0;
        const QString extractedNote =
            m_localImage.extractedFromMergedBootApp ? tr("BootApp Auto-Extracted") : tr("App Image");
        m_localSummaryLabel->setText(
            tr("%1 · %2 · %3 KB (%4 pages) · HW CRC32: 0x%5")
                .arg(m_localImage.sourceFormat, extractedNote)
                .arg(kb, 0, 'f', 1)
                .arg(m_localImage.totalPages)
                .arg(m_localImage.hardwareCrc32, 8, 16, QLatin1Char('0'))
                .toUpper());
    }
    else if (m_localSummaryLabel->text().isEmpty())
    {
        m_localSummaryLabel->setText(tr("No firmware selected."));
    }

    const bool deviceCanUpgrade =
        (m_deviceState == DeviceState::Idle || m_deviceState == DeviceState::UpgradeMode);
    const bool busy = m_isUpgrading || m_isDownloading;

    m_onlineUpgradeBtn->setEnabled(
        !busy && deviceCanUpgrade && m_latestRelease.isValid() && !m_latestRelease.assetUrl.isEmpty());
    m_browseBtn->setEnabled(!busy);
    m_localUpgradeBtn->setEnabled(!busy && deviceCanUpgrade && m_localImage.isValid());
    m_safeAbortBtn->setEnabled(
        m_deviceState == DeviceState::UpgradeMode && m_cancelAllowed && !m_isDownloading);
}

void UpgradePage::updateAppUiStates()
{
    const QString currentTag = QString::fromLatin1(ProtocolConstants::kDesktopVersionTag);
    const QString appSemVer = QString::fromLatin1(CHERRYLINK_APP_VERSION);
    m_appCurrentVerValue->setText(QStringLiteral("%1 (Build %2)").arg(currentTag, appSemVer));

    if (!m_latestAppRelease.isValid())
    {
        if (m_appLatestVerValue->text().isEmpty())
        {
            m_appLatestVerValue->setText(tr("Not Checked"));
            m_appUpdateBadge->setStatus(StatusBadge::Tone::Neutral, tr("Not Checked"));
        }
    }
    else
    {
        m_appLatestVerValue->setText(
            m_latestAppRelease.assetName.isEmpty()
                ? tr("%1 (No matching package for this OS)")
                      .arg(m_latestAppRelease.tagName)
                : QStringLiteral("%1 (%2)")
                      .arg(m_latestAppRelease.tagName, m_latestAppRelease.assetName));

        const int remoteDate = FirmwareImage::parseVersionDate(m_latestAppRelease.tagName);
        const int localDate = FirmwareImage::parseVersionDate(currentTag);
        if (m_latestAppRelease.assetUrl.isEmpty())
        {
            m_appUpdateBadge->setStatus(StatusBadge::Tone::Neutral,
                                        tr("No Compatible Asset"));
        }
        else if (remoteDate > 0 && localDate > 0 && remoteDate > localDate)
        {
            m_appUpdateBadge->setStatus(StatusBadge::Tone::Warning, tr("New Version Available"));
        }
        else if (remoteDate > 0 && localDate > 0 && remoteDate <= localDate)
        {
            m_appUpdateBadge->setStatus(StatusBadge::Tone::Success, tr("Up to Date"));
        }
        else
        {
            m_appUpdateBadge->setStatus(StatusBadge::Tone::Accent, m_latestAppRelease.tagName);
        }
    }

    if (m_appStageLabel->text().isEmpty())
    {
        m_appStageLabel->setText(tr("Idle."));
    }

    m_appCheckBtn->setEnabled(!m_appIsDownloading);
    m_appDownloadBtn->setEnabled(!m_appIsDownloading && m_latestAppRelease.isValid() &&
                                 !m_latestAppRelease.assetUrl.isEmpty());
    m_appCancelBtn->setEnabled(m_appIsDownloading);
}

void UpgradePage::onCheckUpdates()
{
    m_githubClient->checkLatestRelease(AppConfig::instance().githubRepo(),
                                         GithubReleaseClient::ReleaseAssetKind::Firmware);
}

void UpgradePage::onOnlineUpgrade()
{
    if (!m_latestRelease.isValid() || m_latestRelease.assetUrl.isEmpty())
    {
        return;
    }
    m_isDownloading = true;
    m_progressBar->setValue(0);
    m_stageLabel->setText(tr("Starting download: %1").arg(m_latestRelease.assetName));
    updateUiStates();
    m_githubClient->downloadAsset(m_latestRelease.assetUrl, m_latestRelease.assetName);
}

void UpgradePage::onBrowseLocalFile()
{
    const QString path = QFileDialog::getOpenFileName(
        this,
        tr("Select CherryLink Firmware"),
        QString(),
        tr("Firmware Images (*.bin *.hex);;All Files (*.*)"));
    if (path.isEmpty())
    {
        return;
    }

    FirmwareImage img;
    QString err;
    if (!FirmwareImage::loadFromFile(path, img, &err))
    {
        m_localImage = FirmwareImage {};
        m_localPathEdit->clear();
        m_localSummaryLabel->setText(err);
        QMessageBox::warning(this, tr("Invalid Firmware File"), err);
        updateUiStates();
        return;
    }

    m_localImage = img;
    m_localPathEdit->setText(path);
    updateUiStates();
}

void UpgradePage::onStartLocalUpgrade()
{
    if (!m_localImage.isValid())
    {
        return;
    }
    m_isUpgrading = true;
    m_cancelAllowed = true;
    m_progressBar->setValue(0);
    updateUiStates();
    DeviceManager::instance().startFirmwareUpgrade(m_localImage);
}

void UpgradePage::onCheckAppUpdates()
{
    const QString desktopRepo = AppConfig::instance().desktopGithubRepo();
    m_appHintLabel->setText(
        tr("Incremental self-update downloads the latest executable/package from %1, "
           "keeps existing Qt6/libusb DLLs, dap-sidecar, databases and translations, "
           "backs up the old binary, replaces it after exit, and automatically relaunches.")
            .arg(desktopRepo));
    m_desktopGithubClient->checkLatestRelease(desktopRepo,
                                                GithubReleaseClient::ReleaseAssetKind::DesktopApp);
}

void UpgradePage::onStartAppUpdate()
{
    if (!m_latestAppRelease.isValid() || m_latestAppRelease.assetUrl.isEmpty())
    {
        return;
    }
    m_appIsDownloading = true;
    m_appProgressBar->setValue(0);
    m_appStageLabel->setText(tr("Starting download: %1").arg(m_latestAppRelease.assetName));
    updateAppUiStates();
    m_desktopGithubClient->downloadAsset(m_latestAppRelease.assetUrl,
                                         m_latestAppRelease.assetName);
}

void UpgradePage::onCancelAppDownload()
{
    m_desktopGithubClient->abortDownload();
    m_appIsDownloading = false;
    m_appStageLabel->setText(tr("Download cancelled."));
    updateAppUiStates();
}

void UpgradePage::onOpenAppReleasePage()
{
    const QString desktopRepo = AppConfig::instance().desktopGithubRepo();
    QDesktopServices::openUrl(
        QUrl(QStringLiteral("https://github.com/%1/releases").arg(desktopRepo)));
}

} // namespace CherryLink
