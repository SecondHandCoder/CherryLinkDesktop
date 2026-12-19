#include "modules/dap/DapPage.h"

#include "app/ThemeManager.h"
#include "core/AppConfig.h"
#include "core/AppLog.h"
#include "core/DeviceManager.h"
#include "modules/dap/DapFirmwareMerger.h"
#include "modules/dap/DapSidecarClient.h"
#include "modules/dap/DapToolsDialogs.h"
#include "modules/flash/ChipDatabase.h"
#include "modules/flash/HexDocument.h"
#include "modules/flash/HexEditorWidget.h"
#include "widgets/PinoutDiagramWidget.h"

#include <QAction>
#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDir>
#include <QDragEnterEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QJsonArray>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QSplitter>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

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

QString firstDroppedFile(const QMimeData *mime)
{
    if (!mime || !mime->hasUrls())
    {
        return QString();
    }
    const QList<QUrl> urls = mime->urls();
    for (const QUrl &url : urls)
    {
        if (url.isLocalFile())
        {
            const QString local = url.toLocalFile();
            if (QFileInfo(local).isFile())
            {
                return local;
            }
        }
    }
    return QString();
}

} // namespace

DapPage::DapPage(QWidget *parent)
    : QWidget(parent)
    , m_sidecar(new DapSidecarClient(this))
    , m_searchDebounce(new QTimer(this))
    , m_fileDoc(std::make_unique<HexDocument>())
    , m_chipDoc(std::make_unique<HexDocument>())
{
    m_searchDebounce->setSingleShot(true);
    m_searchDebounce->setInterval(180);

    auto *outerLayout = new QHBoxLayout(this);
    outerLayout->setContentsMargins(16, 14, 16, 12);
    outerLayout->setSpacing(14);

    auto *leftCol = new QVBoxLayout();
    leftCol->setContentsMargins(0, 0, 0, 0);
    leftCol->setSpacing(10);

    m_titleLabel = new QLabel(this);
    m_titleLabel->setObjectName(QStringLiteral("PageTitle"));
    m_subtitleLabel = new QLabel(this);
    m_subtitleLabel->setObjectName(QStringLiteral("PageSubtitle"));
    leftCol->addWidget(m_titleLabel);
    leftCol->addWidget(m_subtitleLabel);

    // 1. Connection & Target Group
    m_connGroup = new QGroupBox(this);
    auto *connLayout = new QHBoxLayout(m_connGroup);
    connLayout->setSpacing(8);

    m_ifaceLabel = new QLabel(m_connGroup);
    m_ifaceCombo = new QComboBox(m_connGroup);
    m_ifaceCombo->addItem(QStringLiteral("SWD"), static_cast<int>(PinoutMode::Swd));
    m_ifaceCombo->addItem(QStringLiteral("JTAG"), static_cast<int>(PinoutMode::Jtag));

    m_clockLabel = new QLabel(m_connGroup);
    m_clockCombo = new QComboBox(m_connGroup);
    m_clockCombo->addItem(QStringLiteral("100 kHz"), 100U);
    m_clockCombo->addItem(QStringLiteral("500 kHz"), 500U);
    m_clockCombo->addItem(QStringLiteral("1 MHz"), 1000U);
    m_clockCombo->addItem(QStringLiteral("4.5 MHz"), 4500U);
    m_clockCombo->addItem(QStringLiteral("9 MHz"), 9000U);
    m_clockCombo->addItem(QStringLiteral("18 MHz"), 18000U);
    m_clockCombo->addItem(QStringLiteral("20 MHz"), 20000U);
    m_clockCombo->setCurrentIndex(3); // 4.5 MHz

    m_resetLabel = new QLabel(m_connGroup);
    m_resetCombo = new QComboBox(m_connGroup);

    m_connectBtn = new QPushButton(m_connGroup);
    m_connectBtn->setProperty("variant", QStringLiteral("primary"));
    m_disconnectBtn = new QPushButton(m_connGroup);

    connLayout->addWidget(m_ifaceLabel);
    connLayout->addWidget(m_ifaceCombo);
    connLayout->addWidget(m_clockLabel);
    connLayout->addWidget(m_clockCombo);
    connLayout->addWidget(m_resetLabel);
    connLayout->addWidget(m_resetCombo);
    connLayout->addStretch(1);
    connLayout->addWidget(m_connectBtn);
    connLayout->addWidget(m_disconnectBtn);
    leftCol->addWidget(m_connGroup);

    // 2. Chip & Flash Algorithm Group
    m_chipGroup = new QGroupBox(this);
    auto *chipLayout = new QVBoxLayout(m_chipGroup);
    chipLayout->setSpacing(8);

    auto *chipRow = new QHBoxLayout();
    chipRow->setSpacing(8);
    m_chipSearchEdit = new QLineEdit(m_chipGroup);
    m_chipSearchEdit->setClearButtonEnabled(true);
    m_chipCombo = new QComboBox(m_chipGroup);
    m_chipCombo->setMinimumWidth(210);
    m_importPackBtn = new QPushButton(m_chipGroup);
    m_importIarBtn = new QPushButton(m_chipGroup);
    m_importJflashBtn = new QPushButton(m_chipGroup);
    chipRow->addWidget(m_chipSearchEdit, 1);
    chipRow->addWidget(m_chipCombo, 1);
    chipRow->addWidget(m_importPackBtn);
    chipRow->addWidget(m_importIarBtn);
    chipRow->addWidget(m_importJflashBtn);
    chipLayout->addLayout(chipRow);

    m_chipSummaryLabel = new QLabel(m_chipGroup);
    m_chipSummaryLabel->setObjectName(QStringLiteral("MutedLabel"));
    m_chipSummaryLabel->setWordWrap(true);
    chipLayout->addWidget(m_chipSummaryLabel);
    leftCol->addWidget(m_chipGroup);

    // 3. Firmware & Operations + Dual Hex Views + Log
    m_opsGroup = new QGroupBox(this);
    auto *opsLayout = new QVBoxLayout(m_opsGroup);
    opsLayout->setSpacing(8);

    auto *fileRow = new QHBoxLayout();
    fileRow->setSpacing(8);
    m_fwPathEdit = new QLineEdit(m_opsGroup);
    m_fwPathEdit->setReadOnly(true);
    m_browseFwBtn = new QPushButton(m_opsGroup);
    m_recentFwBtn = new QPushButton(m_opsGroup);
    m_recentFwBtn->setProperty("variant", QStringLiteral("ghost"));
    m_recentFwMenu = new QMenu(this);
    m_recentFwBtn->setMenu(m_recentFwMenu);
    m_baseAddrLabel = new QLabel(m_opsGroup);
    m_baseAddrEdit = new QLineEdit(QStringLiteral("0x08000000"), m_opsGroup);
    m_baseAddrEdit->setMaximumWidth(105);
    m_eraseModeLabel = new QLabel(m_opsGroup);
    m_eraseModeCombo = new QComboBox(m_opsGroup);
    m_eraseModeCombo->addItem(QString(), false); // Sector Erase
    m_eraseModeCombo->addItem(QString(), true);  // Full Chip Erase

    fileRow->addWidget(m_fwPathEdit, 1);
    fileRow->addWidget(m_browseFwBtn);
    fileRow->addWidget(m_recentFwBtn);
    fileRow->addWidget(m_baseAddrLabel);
    fileRow->addWidget(m_baseAddrEdit);
    fileRow->addWidget(m_eraseModeLabel);
    fileRow->addWidget(m_eraseModeCombo);
    opsLayout->addLayout(fileRow);

    auto *btnGrid = new QHBoxLayout();
    btnGrid->setSpacing(6);
    m_fullEraseBtn = new QPushButton(m_opsGroup);
    m_sectorEraseBtn = new QPushButton(m_opsGroup);
    m_programBtn = new QPushButton(m_opsGroup);
    m_programBtn->setProperty("variant", QStringLiteral("primary"));
    m_verifyBtn = new QPushButton(m_opsGroup);
    m_readBtn = new QPushButton(m_opsGroup);
    m_resetRunBtn = new QPushButton(m_opsGroup);
    m_multiFwBtn = new QPushButton(m_opsGroup);
    m_multiFwBtn->setProperty("variant", QStringLiteral("ghost"));
    m_verifyAfterCheck = new QCheckBox(m_opsGroup);
    m_verifyAfterCheck->setChecked(true);
    m_resetAfterCheck = new QCheckBox(m_opsGroup);
    m_resetAfterCheck->setChecked(true);

    btnGrid->addWidget(m_fullEraseBtn);
    btnGrid->addWidget(m_sectorEraseBtn);
    btnGrid->addWidget(m_programBtn);
    btnGrid->addWidget(m_verifyBtn);
    btnGrid->addWidget(m_readBtn);
    btnGrid->addWidget(m_resetRunBtn);
    btnGrid->addWidget(m_multiFwBtn);
    btnGrid->addStretch(1);
    btnGrid->addWidget(m_verifyAfterCheck);
    btnGrid->addWidget(m_resetAfterCheck);
    opsLayout->addLayout(btnGrid);

    m_progressBar = new QProgressBar(m_opsGroup);
    m_progressBar->setRange(0, 100);
    m_progressBar->setValue(0);
    opsLayout->addWidget(m_progressBar);

    m_statusLabel = new QLabel(m_opsGroup);
    m_statusLabel->setObjectName(QStringLiteral("MutedLabel"));
    opsLayout->addWidget(m_statusLabel);

    // Dual Data Panes (Loaded File | Chip Readout) + Log below in vertical splitter
    m_mainVertSplitter = new QSplitter(Qt::Vertical, m_opsGroup);
    m_dataSplitter = new QSplitter(Qt::Horizontal, m_mainVertSplitter);

    // Left Pane: Loaded File Data
    m_filePane = new QFrame(m_dataSplitter);
    m_filePane->setObjectName(QStringLiteral("TerminalFrame"));
    m_filePane->setAcceptDrops(true);
    m_filePane->installEventFilter(this);
    auto *filePaneLayout = new QVBoxLayout(m_filePane);
    filePaneLayout->setContentsMargins(8, 6, 8, 6);
    filePaneLayout->setSpacing(4);
    auto *fileHdr = new QHBoxLayout();
    fileHdr->setSpacing(8);
    m_filePaneTitle = new QLabel(m_filePane);
    m_filePaneTitle->setStyleSheet(QStringLiteral("font-weight: 600;"));
    m_filePaneMeta = new QLabel(m_filePane);
    m_filePaneMeta->setObjectName(QStringLiteral("MutedLabel"));
    fileHdr->addWidget(m_filePaneTitle);
    fileHdr->addWidget(m_filePaneMeta, 1);
    filePaneLayout->addLayout(fileHdr);
    m_fileHexView = new HexEditorWidget(m_fileDoc.get(), m_filePane);
    m_fileHexView->setReadOnly(true);
    m_fileHexView->setFileDropEnabled(true);
    m_fileHexView->setBaseAddress(m_fileBaseAddr);
    m_fileHexView->setMinimumHeight(145);
    filePaneLayout->addWidget(m_fileHexView, 1);

    m_fwPathEdit->setAcceptDrops(true);
    m_fwPathEdit->installEventFilter(this);

    // Right Pane: Chip Readout Data
    auto *chipPane = new QFrame(m_dataSplitter);
    chipPane->setObjectName(QStringLiteral("TerminalFrame"));
    auto *chipPaneLayout = new QVBoxLayout(chipPane);
    chipPaneLayout->setContentsMargins(8, 6, 8, 6);
    chipPaneLayout->setSpacing(4);
    auto *chipHdr = new QHBoxLayout();
    chipHdr->setSpacing(8);
    m_chipPaneTitle = new QLabel(chipPane);
    m_chipPaneTitle->setStyleSheet(QStringLiteral("font-weight: 600;"));
    m_chipPaneMeta = new QLabel(chipPane);
    m_chipPaneMeta->setObjectName(QStringLiteral("MutedLabel"));
    m_saveReadoutBtn = new QPushButton(chipPane);
    m_saveReadoutBtn->setEnabled(false);
    chipHdr->addWidget(m_chipPaneTitle);
    chipHdr->addWidget(m_chipPaneMeta, 1);
    chipHdr->addWidget(m_saveReadoutBtn);
    chipPaneLayout->addLayout(chipHdr);
    m_chipHexView = new HexEditorWidget(m_chipDoc.get(), chipPane);
    m_chipHexView->setReadOnly(true);
    m_chipHexView->setBaseAddress(m_chipBaseAddr);
    m_chipHexView->setMinimumHeight(145);
    chipPaneLayout->addWidget(m_chipHexView, 1);

    m_dataSplitter->addWidget(m_filePane);
    m_dataSplitter->addWidget(chipPane);
    m_dataSplitter->setStretchFactor(0, 1);
    m_dataSplitter->setStretchFactor(1, 1);

    m_logEdit = new QPlainTextEdit(m_mainVertSplitter);
    m_logEdit->setReadOnly(true);
    m_logEdit->setMaximumBlockCount(500);
    m_logEdit->setMinimumHeight(75);
    m_logEdit->setStyleSheet(
        QStringLiteral("font-family: 'Cascadia Mono', 'Consolas', monospace; font-size: 11px;"));

    m_mainVertSplitter->addWidget(m_dataSplitter);
    m_mainVertSplitter->addWidget(m_logEdit);
    m_mainVertSplitter->setStretchFactor(0, 3);
    m_mainVertSplitter->setStretchFactor(1, 1);
    opsLayout->addWidget(m_mainVertSplitter, 1);

    leftCol->addWidget(m_opsGroup, 1);
    outerLayout->addLayout(leftCol, 1);

    m_pinoutWidget = new PinoutDiagramWidget(this);
    outerLayout->addWidget(m_pinoutWidget, 0);

    // Signal wiring
    connect(m_ifaceCombo, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int) {
        updatePinoutFromSelection();
        if (!m_restoringConfig)
        {
            AppConfig::instance().setDapInterface(m_ifaceCombo->currentData().toInt());
        }
    });
    connect(m_clockCombo, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int) {
        if (!m_restoringConfig)
        {
            AppConfig::instance().setDapClockKhz(selectedSpeedKhz());
        }
    });
    connect(m_resetCombo, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int idx) {
        if (!m_restoringConfig)
        {
            AppConfig::instance().setDapResetMode(idx);
        }
    });
    connect(m_eraseModeCombo, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int idx) {
        if (!m_restoringConfig)
        {
            AppConfig::instance().setDapEraseMode(idx);
        }
    });
    connect(m_verifyAfterCheck, &QCheckBox::toggled, this, [this](bool checked) {
        if (!m_restoringConfig)
        {
            AppConfig::instance().setDapVerifyAfter(checked);
        }
    });
    connect(m_resetAfterCheck, &QCheckBox::toggled, this, [this](bool checked) {
        if (!m_restoringConfig)
        {
            AppConfig::instance().setDapResetAfter(checked);
        }
    });
    connect(m_chipSearchEdit, &QLineEdit::textChanged, this, [this]() {
        if (!m_restoringConfig)
        {
            AppConfig::instance().setDapLastSearch(m_chipSearchEdit->text());
        }
        m_searchDebounce->start();
    });
    connect(m_searchDebounce, &QTimer::timeout, this, [this]() {
        queryTargets(m_chipSearchEdit->text());
    });
    connect(m_chipCombo,
            qOverload<int>(&QComboBox::currentIndexChanged),
            this,
            &DapPage::onTargetComboChanged);

    connect(m_connectBtn, &QPushButton::clicked, this, &DapPage::onConnectClicked);
    connect(m_disconnectBtn, &QPushButton::clicked, this, &DapPage::onDisconnectClicked);
    connect(m_importPackBtn, &QPushButton::clicked, this, &DapPage::onImportKeilClicked);
    connect(m_importIarBtn, &QPushButton::clicked, this, &DapPage::onImportIarClicked);
    connect(m_importJflashBtn, &QPushButton::clicked, this, &DapPage::onImportJflashClicked);
    connect(m_browseFwBtn, &QPushButton::clicked, this, &DapPage::onBrowseFirmwareClicked);
    connect(m_fileHexView, &HexEditorWidget::fileDropped, this, &DapPage::loadFirmwareFile);
    connect(m_fullEraseBtn, &QPushButton::clicked, this, &DapPage::onFullEraseClicked);
    connect(m_sectorEraseBtn, &QPushButton::clicked, this, &DapPage::onSectorEraseClicked);
    connect(m_programBtn, &QPushButton::clicked, this, &DapPage::onProgramClicked);
    connect(m_verifyBtn, &QPushButton::clicked, this, &DapPage::onVerifyClicked);
    connect(m_readBtn, &QPushButton::clicked, this, &DapPage::onReadFlashClicked);
    connect(m_saveReadoutBtn, &QPushButton::clicked, this, &DapPage::onSaveReadoutClicked);
    connect(m_resetRunBtn, &QPushButton::clicked, this, &DapPage::onResetRunClicked);
    connect(m_multiFwBtn, &QPushButton::clicked, this, &DapPage::onMultiFirmwareClicked);

    connect(m_sidecar, &DapSidecarClient::progressReceived, this,
            [this](quint64, const QString &, int percent, quint64, quint64, const QString &msg) {
                m_progressBar->setValue(qBound(0, percent, 100));
                if (!msg.isEmpty())
                {
                    setStatusText(msg);
                }
            });
    connect(m_sidecar, &DapSidecarClient::logReceived, this,
            [this](const QString &lvl, const QString &msg) {
                appendLogLine(msg, lvl == QStringLiteral("error") || lvl == QStringLiteral("warn"));
            });

    auto &dm = DeviceManager::instance();
    connect(&dm, &DeviceManager::stateChanged, this,
            [this](DeviceState st, PinoutMode) {
                if (m_pendingConnect && st == DeviceState::DapMode)
                {
                    m_pendingConnect = false;
                    QTimer::singleShot(60, this, &DapPage::startSidecarConnect);
                }
                else if (st == DeviceState::Disconnected && (m_targetConnected || m_pendingConnect))
                {
                    m_pendingConnect = false;
                    m_targetConnected = false;
                    m_connectedTargetName.clear();
                    m_connectedFlashSize = 0ULL;
                    m_sidecar->sendRequest(QStringLiteral("disconnect"), QJsonObject());
                    setStatusText(tr("CherryLink USB device disconnected"), true);
                    appendLogLine(tr("USB probe removed; closed probe-rs session."), true);
                }
                updateControlStates();
            });
    connect(&dm, &DeviceManager::modeTransitionFailed, this, [this](const QString &reason) {
        if (m_pendingConnect)
        {
            m_pendingConnect = false;
            setDapOperationBusy(false);
            setStatusText(reason, true);
            appendLogLine(reason, true);
        }
        updateControlStates();
    });

    retranslateUi();

    // Restore persisted DAP configuration
    m_restoringConfig = true;
    auto &cfg = AppConfig::instance();
    const int savedIfaceIdx = m_ifaceCombo->findData(cfg.dapInterface());
    if (savedIfaceIdx >= 0)
    {
        m_ifaceCombo->setCurrentIndex(savedIfaceIdx);
    }
    const int savedClockIdx = m_clockCombo->findData(cfg.dapClockKhz());
    if (savedClockIdx >= 0)
    {
        m_clockCombo->setCurrentIndex(savedClockIdx);
    }
    m_resetCombo->setCurrentIndex(qBound(0, cfg.dapResetMode(), m_resetCombo->count() - 1));
    m_eraseModeCombo->setCurrentIndex(qBound(0, cfg.dapEraseMode(), m_eraseModeCombo->count() - 1));
    m_verifyAfterCheck->setChecked(cfg.dapVerifyAfter());
    m_resetAfterCheck->setChecked(cfg.dapResetAfter());
    m_chipSearchEdit->blockSignals(true);
    m_chipSearchEdit->setText(cfg.dapLastSearch());
    m_chipSearchEdit->blockSignals(false);
    m_pendingRestoreTarget = cfg.dapLastTarget();
    m_restoringConfig = false;

    updatePinoutFromSelection();
    updateControlStates();

    // Populate initial target catalog via probe-rs sidecar asynchronously
    QTimer::singleShot(250, this, [this]() {
        const QString initialQuery = m_chipSearchEdit->text().trimmed();
        queryTargets(initialQuery.isEmpty() ? QStringLiteral("STM32F103") : initialQuery);
    });
}

DapPage::~DapPage()
{
    shutdownSidecar();
}

void DapPage::shutdownSidecar()
{
    if (m_sidecar)
    {
        m_sidecar->shutdown();
    }
}

void DapPage::setLocked(bool locked)
{
    m_globalLocked = locked;
    updateControlStates();
}

void DapPage::setDapOperationBusy(bool busy)
{
    m_dapOpRunning = busy;
    DeviceManager::instance().setExternalOperationLocked(busy);
    updateControlStates();
}

void DapPage::updateControlStates()
{
    const bool idleState = (DeviceManager::instance().state() == DeviceState::Idle);
    const bool dapState = (DeviceManager::instance().state() == DeviceState::DapMode);
    const bool interactive = !m_dapOpRunning && (!m_globalLocked || m_targetConnected);

    m_ifaceCombo->setEnabled(interactive && !m_targetConnected);
    m_clockCombo->setEnabled(interactive && !m_targetConnected);
    m_resetCombo->setEnabled(interactive && !m_targetConnected);
    m_connectBtn->setEnabled(!m_globalLocked && !m_dapOpRunning && !m_pendingConnect &&
                             !m_targetConnected && idleState);
    m_disconnectBtn->setEnabled(!m_dapOpRunning && (m_targetConnected || dapState));

    m_chipSearchEdit->setEnabled(interactive && !m_targetConnected);
    m_chipCombo->setEnabled(interactive && !m_targetConnected);
    m_importPackBtn->setEnabled(interactive);
    m_importIarBtn->setEnabled(interactive);
    m_importJflashBtn->setEnabled(interactive);

    m_fwPathEdit->setEnabled(interactive);
    m_browseFwBtn->setEnabled(interactive);
    m_recentFwBtn->setEnabled(interactive);
    m_multiFwBtn->setEnabled(interactive);
    m_fileHexView->setFileDropEnabled(interactive);
    m_baseAddrEdit->setEnabled(interactive);
    m_eraseModeCombo->setEnabled(interactive);
    m_verifyAfterCheck->setEnabled(interactive);
    m_resetAfterCheck->setEnabled(interactive);
    m_saveReadoutBtn->setEnabled(!m_dapOpRunning && !m_chipDoc->isEmpty());

    const bool opsReady = !m_dapOpRunning && m_targetConnected;
    m_fullEraseBtn->setEnabled(opsReady);
    m_sectorEraseBtn->setEnabled(opsReady);
    m_programBtn->setEnabled(opsReady);
    m_verifyBtn->setEnabled(opsReady);
    m_readBtn->setEnabled(opsReady);
    m_resetRunBtn->setEnabled(opsReady);
}

void DapPage::changeEvent(QEvent *event)
{
    if (event && event->type() == QEvent::LanguageChange)
    {
        retranslateUi();
    }
    QWidget::changeEvent(event);
}

void DapPage::retranslateUi()
{
    m_titleLabel->setText(tr("CMSIS-DAP Programmer"));
    m_subtitleLabel->setText(
        tr("SWD / JTAG target programming powered by probe-rs sidecar & Keil/IAR/J-Flash algorithms"));

    m_connGroup->setTitle(tr("Connection & Target"));
    m_ifaceLabel->setText(tr("Interface:"));
    m_clockLabel->setText(tr("Clock:"));
    m_resetLabel->setText(tr("Reset Mode:"));

    const int resetIdx = qMax(0, m_resetCombo->currentIndex());
    m_resetCombo->blockSignals(true);
    m_resetCombo->clear();
    m_resetCombo->addItems({tr("Normal"),
                            tr("Under Reset"),
                            tr("Software (SYSRESETREQ)"),
                            tr("Hardware (nRESET)")});
    m_resetCombo->setCurrentIndex(resetIdx < m_resetCombo->count() ? resetIdx : 0);
    m_resetCombo->blockSignals(false);

    m_connectBtn->setText(tr("Connect"));
    m_disconnectBtn->setText(tr("Disconnect"));

    m_chipGroup->setTitle(tr("Chip & Flash Algorithm"));
    m_chipSearchEdit->setPlaceholderText(
        tr("Search vendor or MCU (e.g. STM32F103, CH32F205)..."));
    m_importPackBtn->setText(tr("Import .pack / .FLM"));
    m_importIarBtn->setText(tr("Import IAR (.board/.out)"));
    m_importJflashBtn->setText(tr("Import J-Flash"));

    if (m_targets.isEmpty())
    {
        m_chipSummaryLabel->setText(
            tr("Select a built-in target or import Keil .pack/.FLM, IAR or J-Flash loader packs."));
    }

    m_opsGroup->setTitle(tr("Firmware & Flash Operations"));
    m_fwPathEdit->setPlaceholderText(
        tr("Select or drop firmware (.bin / .hex / .srec / .s19 / .elf)..."));
    m_browseFwBtn->setText(tr("Browse..."));
    m_recentFwBtn->setText(tr("Recent"));
    m_baseAddrLabel->setText(tr("Base Addr:"));
    m_eraseModeLabel->setText(tr("Program Erase:"));
    m_eraseModeCombo->setItemText(0, tr("Sector Erase"));
    m_eraseModeCombo->setItemText(1, tr("Full Chip Erase"));
    m_fullEraseBtn->setText(tr("Full Erase"));
    m_sectorEraseBtn->setText(tr("Sector Erase"));
    m_programBtn->setText(tr("Program"));
    m_verifyBtn->setText(tr("Verify"));
    m_readBtn->setText(tr("Read Flash"));
    m_resetRunBtn->setText(tr("Reset Run"));
    m_multiFwBtn->setText(tr("Multi-FW"));
    m_verifyAfterCheck->setText(tr("Verify"));
    m_resetAfterCheck->setText(tr("Reset Run"));
    rebuildRecentMenu();

    m_filePaneTitle->setText(tr("Loaded File Data"));
    if (m_fileDoc->isEmpty())
    {
        m_filePaneMeta->setText(tr("No file loaded"));
    }
    m_chipPaneTitle->setText(tr("Chip Readout Data"));
    if (m_chipDoc->isEmpty())
    {
        m_chipPaneMeta->setText(tr("No chip readout"));
    }
    m_saveReadoutBtn->setText(tr("Save Readout"));

    if (!m_targetConnected && !m_dapOpRunning)
    {
        setStatusText(tr("Ready — connect CherryLink probe to start SWD/JTAG session."));
    }
}

void DapPage::updatePinoutFromSelection()
{
    const int val = m_ifaceCombo->currentData().toInt();
    m_pinoutWidget->setMode(static_cast<PinoutMode>(val));
}

QString DapPage::storageDirPath() const
{
    QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    if (dir.isEmpty())
    {
        dir = QDir::tempPath() + QStringLiteral("/CherryLink");
    }
    return dir;
}

QString DapPage::tempWorkFile(const QString &name) const
{
    const QString root = QStandardPaths::writableLocation(QStandardPaths::TempLocation);
    QDir dir(QDir(root).filePath(QStringLiteral("CherryLinkDap")));
    (void)dir.mkpath(QStringLiteral("."));
    return dir.filePath(name);
}

QJsonObject DapPage::baseParamsWithStorage() const
{
    QJsonObject obj;
    obj.insert(QStringLiteral("storage_dir"), storageDirPath());
    return obj;
}

quint32 DapPage::selectedSpeedKhz() const
{
    return m_clockCombo->currentData().toUInt();
}

QString DapPage::selectedResetModeKey() const
{
    switch (m_resetCombo->currentIndex())
    {
    case 1:
        return QStringLiteral("under_reset");
    case 2:
        return QStringLiteral("software");
    case 3:
        return QStringLiteral("hardware");
    case 0:
    default:
        return QStringLiteral("normal");
    }
}

QString DapPage::selectedTargetName() const
{
    const int idx = m_chipCombo->currentIndex();
    if (idx >= 0 && idx < m_targets.size())
    {
        return m_targets.at(idx).name;
    }
    return QString();
}

void DapPage::queryTargets(const QString &query)
{
    QJsonObject params = baseParamsWithStorage();
    params.insert(QStringLiteral("query"), query.trimmed());
    params.insert(QStringLiteral("limit"), 80);

    m_sidecar->sendRequest(QStringLiteral("list_targets"), params,
                           [this](bool ok, const QJsonObject &res, const QString &err) {
                               if (!ok)
                               {
                                   appendLogLine(err, true);
                                   return;
                               }
                               const QJsonArray arr = res.value(QStringLiteral("targets")).toArray();
                               m_targets.clear();
                               m_chipCombo->blockSignals(true);
                               m_chipCombo->clear();
                               for (const QJsonValue &v : arr)
                               {
                                   const QJsonObject o = v.toObject();
                                   TargetItem item;
                                   item.name = o.value(QStringLiteral("name")).toString();
                                   item.vendor = o.value(QStringLiteral("vendor")).toString();
                                   item.source = o.value(QStringLiteral("source")).toString();
                                   item.flashStart = static_cast<uint64_t>(
                                       jsonToInt64(o.value(QStringLiteral("flash_start"))));
                                   item.flashSize = static_cast<uint64_t>(
                                       jsonToInt64(o.value(QStringLiteral("flash_size"))));
                                   item.ramStart = static_cast<uint64_t>(
                                       jsonToInt64(o.value(QStringLiteral("ram_start"))));
                                   item.ramSize = static_cast<uint64_t>(
                                       jsonToInt64(o.value(QStringLiteral("ram_size"))));
                                   for (const QJsonValue &a :
                                        o.value(QStringLiteral("algorithms")).toArray())
                                   {
                                       item.algorithms.push_back(a.toString());
                                   }
                                   m_targets.push_back(item);
                                   m_chipCombo->addItem(
                                       QStringLiteral("%1 (%2)").arg(item.name, item.vendor));
                               }
                               m_chipCombo->blockSignals(false);
                               if (!m_pendingRestoreTarget.isEmpty())
                               {
                                   for (int i = 0; i < m_targets.size(); ++i)
                                   {
                                       if (m_targets.at(i).name.compare(m_pendingRestoreTarget,
                                                                        Qt::CaseInsensitive) == 0)
                                       {
                                           m_chipCombo->setCurrentIndex(i);
                                           break;
                                       }
                                   }
                                   m_pendingRestoreTarget.clear();
                               }
                               onTargetComboChanged(m_chipCombo->currentIndex());
                           });
}

void DapPage::onTargetComboChanged(int index)
{
    if (index < 0 || index >= m_targets.size())
    {
        m_chipSummaryLabel->setText(tr("No matching MCU target found."));
        return;
    }
    const TargetItem &t = m_targets.at(index);
    if (!m_restoringConfig)
    {
        AppConfig::instance().setDapLastTarget(t.name);
    }
    m_baseAddrEdit->setText(
        QStringLiteral("0x%1").arg(t.flashStart, 8, 16, QLatin1Char('0')).toUpper());
    m_chipSummaryLabel->setText(
        tr("%1 · %2 · Flash: 0x%3 (%4 KB) · RAM: %5 KB · Algo: %6")
            .arg(t.vendor,
                 t.source,
                 QStringLiteral("%1").arg(t.flashStart, 8, 16, QLatin1Char('0')).toUpper())
            .arg(t.flashSize / 1024ULL)
            .arg(t.ramSize / 1024ULL)
            .arg(t.algorithms.isEmpty() ? QStringLiteral("auto") : t.algorithms.join(QStringLiteral(", "))));
}

void DapPage::onConnectClicked()
{
    auto &dm = DeviceManager::instance();
    if (dm.state() != DeviceState::Idle)
    {
        setStatusText(tr("Device must be connected and in Idle state before entering DapMode."), true);
        return;
    }

    QString startErr;
    if (!m_sidecar->ensureStarted(&startErr))
    {
        setStatusText(startErr, true);
        appendLogLine(startErr, true);
        return;
    }

    m_pendingConnect = true;
    setDapOperationBusy(true);
    setStatusText(tr("Releasing Qt libusb handle -> entering DapMode..."));
    appendLogLine(tr("Switching CherryLink hardware into DapMode (releasing libusb handle)..."));

    const auto iface = static_cast<PinoutMode>(m_ifaceCombo->currentData().toInt());
    dm.enterDapMode(iface);
}

void DapPage::startSidecarConnect()
{
    const auto &id = DeviceManager::instance().currentIdentity();
    const auto iface = static_cast<PinoutMode>(m_ifaceCombo->currentData().toInt());

    QJsonObject params = baseParamsWithStorage();
    params.insert(QStringLiteral("serial"), id.serialNumber);
    params.insert(QStringLiteral("protocol"),
                  iface == PinoutMode::Jtag ? QStringLiteral("jtag") : QStringLiteral("swd"));
    params.insert(QStringLiteral("speed_khz"), static_cast<qint64>(selectedSpeedKhz()));
    params.insert(QStringLiteral("chip"), selectedTargetName());
    params.insert(QStringLiteral("reset_mode"), selectedResetModeKey());

    setStatusText(tr("Connecting to target via probe-rs..."));
    m_sidecar->sendRequest(QStringLiteral("connect"), params,
                           [this](bool ok, const QJsonObject &res, const QString &err) {
                               setDapOperationBusy(false);
                               if (!ok)
                               {
                                   m_targetConnected = false;
                                   m_connectedFlashSize = 0ULL;
                                   setStatusText(err, true);
                                   appendLogLine(err, true);
                                   DeviceManager::instance().exitDapModeToIdle();
                                   updateControlStates();
                                   return;
                               }
                               m_targetConnected = true;
                               m_connectedTargetName =
                                   res.value(QStringLiteral("target")).toString();
                               m_connectedFlashStart = static_cast<uint64_t>(
                                   jsonToInt64(res.value(QStringLiteral("flash_start")),
                                               0x08000000LL));
                               m_connectedFlashSize = static_cast<uint64_t>(
                                   jsonToInt64(res.value(QStringLiteral("flash_size")), 0));
                               const quint32 actualKhz = static_cast<quint32>(
                                   jsonToInt64(res.value(QStringLiteral("actual_speed_khz"))));
                               const QString msg =
                                   tr("Connected: %1 (%2) @ %3 kHz")
                                       .arg(m_connectedTargetName,
                                            res.value(QStringLiteral("architecture")).toString())
                                       .arg(actualKhz);
                               setStatusText(msg);
                               appendLogLine(msg);
                               updateControlStates();
                           });
}

void DapPage::onDisconnectClicked()
{
    setDapOperationBusy(true);
    setStatusText(tr("Disconnecting target & reclaiming USB handle..."));
    m_sidecar->sendRequest(QStringLiteral("disconnect"), QJsonObject(),
                           [this](bool, const QJsonObject &, const QString &) {
                               m_targetConnected = false;
                               m_connectedTargetName.clear();
                               m_connectedFlashSize = 0ULL;
                               setDapOperationBusy(false);
                               DeviceManager::instance().exitDapModeToIdle();
                               setStatusText(tr("Disconnected (CN1 pins returned to Hi-Z)"));
                               appendLogLine(tr("Disconnected target; Qt reclaimed libusb handle."));
                               updateControlStates();
                           });
}

void DapPage::onImportKeilClicked()
{
    const QString path = QFileDialog::getOpenFileName(
        this,
        tr("Import Keil Flash Algorithm"),
        AppConfig::instance().lastDir(QStringLiteral("dap")),
        tr("Keil Pack / FLM (*.pack *.FLM *.flm);;All Files (*.*)"));
    if (path.isEmpty())
    {
        return;
    }
    AppConfig::instance().setLastDirFromFile(QStringLiteral("dap"), path);

    QJsonObject params = baseParamsWithStorage();
    params.insert(QStringLiteral("path"), path);
    setDapOperationBusy(true);
    setStatusText(tr("Importing Keil algorithm..."));
    m_sidecar->sendRequest(QStringLiteral("import_keil"), params,
                           [this](bool ok, const QJsonObject &res, const QString &err) {
                               setDapOperationBusy(false);
                               if (!ok)
                               {
                                   setStatusText(err, true);
                                   appendLogLine(err, true);
                                   return;
                               }
                               const QJsonArray arr = res.value(QStringLiteral("imported")).toArray();
                               const QString first = arr.isEmpty()
                                                         ? QString()
                                                         : arr.at(0).toObject().value(QStringLiteral("name")).toString();
                               const QString msg =
                                   tr("Imported %1 Keil target(s) successfully.").arg(arr.size());
                               setStatusText(msg);
                               appendLogLine(msg);
                               m_chipSearchEdit->setText(first);
                               queryTargets(first);
                           });
}

void DapPage::onImportIarClicked()
{
    const QString path = QFileDialog::getOpenFileName(
        this,
        tr("Import IAR Flash Loader"),
        AppConfig::instance().lastDir(QStringLiteral("dap")),
        tr("IAR Board / Flash / ELF (*.board *.flash *.out);;All Files (*.*)"));
    if (path.isEmpty())
    {
        return;
    }
    AppConfig::instance().setLastDirFromFile(QStringLiteral("dap"), path);

    QJsonObject params = baseParamsWithStorage();
    params.insert(QStringLiteral("path"), path);
    setDapOperationBusy(true);
    setStatusText(tr("Importing IAR algorithm..."));
    m_sidecar->sendRequest(QStringLiteral("import_iar"), params,
                           [this](bool ok, const QJsonObject &res, const QString &err) {
                               setDapOperationBusy(false);
                               if (!ok)
                               {
                                   setStatusText(err, true);
                                   appendLogLine(err, true);
                                   return;
                               }
                               const QJsonArray arr = res.value(QStringLiteral("imported")).toArray();
                               const QString first = arr.isEmpty()
                                                         ? QString()
                                                         : arr.at(0).toObject().value(QStringLiteral("name")).toString();
                               const QString msg =
                                   tr("Imported %1 IAR loader entry(s).").arg(arr.size());
                               setStatusText(msg);
                               appendLogLine(msg);
                               m_chipSearchEdit->setText(first);
                               queryTargets(first);
                           });
}

void DapPage::onImportJflashClicked()
{
    const QString path = QFileDialog::getOpenFileName(
        this,
        tr("Import J-Flash / J-Link Pack"),
        AppConfig::instance().lastDir(QStringLiteral("dap")),
        tr("J-Flash / J-Link Pack (JLinkDevices.xml *.xml *.zip *.FLM *.flm *.elf *.jflash);;All Files (*.*)"));
    if (path.isEmpty())
    {
        return;
    }
    AppConfig::instance().setLastDirFromFile(QStringLiteral("dap"), path);

    QJsonObject params = baseParamsWithStorage();
    params.insert(QStringLiteral("path"), path);
    setDapOperationBusy(true);
    setStatusText(tr("Importing J-Flash loader pack..."));
    m_sidecar->sendRequest(QStringLiteral("import_jflash"), params,
                           [this](bool ok, const QJsonObject &res, const QString &err) {
                               setDapOperationBusy(false);
                               if (!ok)
                               {
                                   setStatusText(err, true);
                                   appendLogLine(err, true);
                                   QMessageBox::warning(this, tr("Import J-Flash"), err);
                                   return;
                               }
                               const QJsonArray arr = res.value(QStringLiteral("imported")).toArray();
                               const QString first = arr.isEmpty()
                                                         ? QString()
                                                         : arr.at(0).toObject().value(QStringLiteral("name")).toString();
                               const QString msg =
                                   tr("Imported %1 J-Flash target(s) successfully.").arg(arr.size());
                               setStatusText(msg);
                               appendLogLine(msg);
                               m_chipSearchEdit->setText(first);
                               queryTargets(first);
                           });
}

bool DapPage::eventFilter(QObject *watched, QEvent *event)
{
    if ((watched == m_filePane || watched == m_fwPathEdit) && event)
    {
        const bool canDrop = m_browseFwBtn && m_browseFwBtn->isEnabled();
        if (event->type() == QEvent::DragEnter)
        {
            auto *de = static_cast<QDragEnterEvent *>(event);
            if (canDrop && !firstDroppedFile(de->mimeData()).isEmpty())
            {
                de->acceptProposedAction();
                return true;
            }
        }
        else if (event->type() == QEvent::DragMove)
        {
            auto *de = static_cast<QDragMoveEvent *>(event);
            if (canDrop && !firstDroppedFile(de->mimeData()).isEmpty())
            {
                de->acceptProposedAction();
                return true;
            }
        }
        else if (event->type() == QEvent::Drop)
        {
            auto *de = static_cast<QDropEvent *>(event);
            const QString dropped = firstDroppedFile(de->mimeData());
            if (canDrop && !dropped.isEmpty())
            {
                de->acceptProposedAction();
                loadFirmwareFile(dropped);
                return true;
            }
        }
    }
    return QWidget::eventFilter(watched, event);
}

void DapPage::loadFirmwareFile(const QString &path)
{
    if (path.isEmpty() || !QFileInfo(path).isFile())
    {
        return;
    }
    if (m_dapOpRunning || (m_globalLocked && !m_targetConnected))
    {
        return;
    }
    if (path != tempWorkFile(QStringLiteral("dap_merged_firmware.srec")))
    {
        AppConfig::instance().setLastDirFromFile(QStringLiteral("dap"), path);
        AppConfig::instance().addRecentFile(QStringLiteral("dap"), path);
        rebuildRecentMenu();
    }
    m_fwPathEdit->setText(path);
    appendLogLine(tr("Selected firmware: %1").arg(path));
    loadFirmwarePreview(path);
}

void DapPage::rebuildRecentMenu()
{
    if (!m_recentFwMenu)
    {
        return;
    }
    m_recentFwMenu->clear();
    const QStringList files = AppConfig::instance().recentFiles(QStringLiteral("dap"));
    if (files.isEmpty())
    {
        QAction *emptyAct = m_recentFwMenu->addAction(tr("(No recent files)"));
        emptyAct->setEnabled(false);
        return;
    }
    for (const QString &f : files)
    {
        const QFileInfo fi(f);
        QAction *act = m_recentFwMenu->addAction(QStringLiteral("%1  (%2)").arg(fi.fileName(), f));
        act->setToolTip(f);
        connect(act, &QAction::triggered, this, [this, f]() {
            if (!QFileInfo::exists(f))
            {
                QMessageBox::warning(this, tr("File Missing"), tr("File does not exist:\n%1").arg(f));
                return;
            }
            loadFirmwareFile(f);
        });
    }
    m_recentFwMenu->addSeparator();
    QAction *clearAct = m_recentFwMenu->addAction(tr("Clear Recent"));
    connect(clearAct, &QAction::triggered, this, [this]() {
        AppConfig::instance().clearRecentFiles(QStringLiteral("dap"));
        rebuildRecentMenu();
    });
}

void DapPage::onBrowseFirmwareClicked()
{
    const QString path = QFileDialog::getOpenFileName(
        this,
        tr("Select Target Firmware"),
        AppConfig::instance().lastDir(QStringLiteral("dap")),
        tr("Firmware Files (*.bin *.hex *.ihex *.ihx *.srec *.s19 *.s28 *.s37 *.mot *.elf *.axf *.out);;"
           "Intel HEX (*.hex *.ihex *.ihx);;"
           "Motorola S-Record (*.srec *.s19 *.s28 *.s37 *.mot);;"
           "ELF / AXF (*.elf *.axf *.out);;"
           "Binary (*.bin);;All Files (*.*)"));
    if (!path.isEmpty())
    {
        loadFirmwareFile(path);
    }
}

void DapPage::loadFirmwarePreview(const QString &path)
{
    QString startErr;
    if (!m_sidecar->ensureStarted(&startErr))
    {
        appendLogLine(startErr, true);
        return;
    }

    bool okAddr = false;
    quint64 baseAddr = m_baseAddrEdit->text().trimmed().toULongLong(&okAddr, 16);
    if (!okAddr)
    {
        baseAddr = 0x08000000ULL;
    }

    const QString previewPath = tempWorkFile(QStringLiteral("dap_file_preview.bin"));
    QJsonObject params;
    params.insert(QStringLiteral("path"), path);
    params.insert(QStringLiteral("base_address"), static_cast<qint64>(baseAddr));
    params.insert(QStringLiteral("output_path"), previewPath);

    m_sidecar->sendRequest(
        QStringLiteral("inspect_firmware"),
        params,
        [this, path](bool ok, const QJsonObject &res, const QString &err) {
            if (!ok)
            {
                m_filePaneMeta->setText(err);
                appendLogLine(err, true);
                return;
            }
            const QString outPath = res.value(QStringLiteral("output_path")).toString();
            const QString fmt = res.value(QStringLiteral("format")).toString();
            const uint64_t flatBase = static_cast<uint64_t>(
                jsonToInt64(res.value(QStringLiteral("base_address")), 0x08000000LL));
            const int segCount = res.value(QStringLiteral("segment_count")).toInt(1);

            QString loadErr;
            if (!m_fileDoc->loadFromFile(outPath, 0U, &loadErr))
            {
                m_filePaneMeta->setText(loadErr);
                appendLogLine(loadErr, true);
                return;
            }
            m_fileBaseAddr = flatBase;
            m_fileHexView->setBaseAddress(flatBase);
            m_fileHexView->refreshFromDocument();
            if (fmt != QStringLiteral("BIN"))
            {
                m_baseAddrEdit->setText(
                    QStringLiteral("0x%1").arg(flatBase, 8, 16, QLatin1Char('0')).toUpper());
            }

            m_filePaneMeta->setText(
                tr("%1 · 0x%2 · %3 · %4 seg(s)")
                    .arg(fmt)
                    .arg(flatBase, 8, 16, QLatin1Char('0'))
                    .toUpper()
                    .arg(ChipEntry::formatCapacity(m_fileDoc->size()))
                    .arg(segCount));
        });
}

void DapPage::loadChipDumpFile(const QString &filePath, uint64_t baseAddr, const QString &tag)
{
    if (filePath.isEmpty() || !QFileInfo::exists(filePath))
    {
        return;
    }
    QString err;
    if (!m_chipDoc->loadFromFile(filePath, 0U, &err))
    {
        m_chipPaneMeta->setText(err);
        appendLogLine(err, true);
        return;
    }
    m_chipBaseAddr = baseAddr;
    m_chipHexView->setBaseAddress(baseAddr);
    m_chipHexView->refreshFromDocument();
    m_chipPaneMeta->setText(
        tr("%1 · 0x%2 · %3")
            .arg(tag)
            .arg(baseAddr, 8, 16, QLatin1Char('0'))
            .toUpper()
            .arg(ChipEntry::formatCapacity(m_chipDoc->size())));
    updateControlStates();
}

void DapPage::onFullEraseClicked()
{
    if (QMessageBox::question(this,
                              tr("Confirm Full Erase"),
                              tr("Erase entire target Flash memory on %1?")
                                  .arg(m_connectedTargetName.isEmpty() ? tr("target")
                                                                       : m_connectedTargetName)) !=
        QMessageBox::Yes)
    {
        return;
    }

    m_progressBar->setValue(0);
    setDapOperationBusy(true);
    m_sidecar->sendRequest(QStringLiteral("erase_all"), QJsonObject(),
                           [this](bool ok, const QJsonObject &, const QString &err) {
                               setDapOperationBusy(false);
                               m_progressBar->setValue(ok ? 100 : 0);
                               const QString msg = ok ? tr("Full chip erase completed.") : err;
                               setStatusText(msg, !ok);
                               appendLogLine(msg, !ok);
                           });
}

void DapPage::onSectorEraseClicked()
{
    bool okAddr = false;
    const quint64 addr = m_baseAddrEdit->text().trimmed().toULongLong(&okAddr, 16);
    if (!okAddr)
    {
        setStatusText(tr("Invalid hex base address"), true);
        return;
    }

    bool okLen = false;
    const int lenKb = QInputDialog::getInt(
        this,
        tr("Sector Erase"),
        tr("Erase length starting at 0x%1 (KB):").arg(addr, 8, 16, QLatin1Char('0')).toUpper(),
        16, 1, 16384, 4, &okLen);
    if (!okLen)
    {
        return;
    }

    QJsonObject params;
    params.insert(QStringLiteral("address"), static_cast<qint64>(addr));
    params.insert(QStringLiteral("length"), static_cast<qint64>(lenKb) * 1024LL);

    m_progressBar->setValue(0);
    setDapOperationBusy(true);
    m_sidecar->sendRequest(QStringLiteral("erase_range"), params,
                           [this](bool ok, const QJsonObject &res, const QString &err) {
                               setDapOperationBusy(false);
                               m_progressBar->setValue(ok ? 100 : 0);
                               const QString msg =
                                   ok ? tr("Erased %1 sector(s).")
                                            .arg(res.value(QStringLiteral("erased_sectors")).toInt())
                                      : err;
                               setStatusText(msg, !ok);
                               appendLogLine(msg, !ok);
                           });
}

void DapPage::onProgramClicked()
{
    const QString path = m_fwPathEdit->text().trimmed();
    if (path.isEmpty())
    {
        setStatusText(tr("Please select a firmware file first."), true);
        return;
    }

    bool okAddr = false;
    const quint64 baseAddr = m_baseAddrEdit->text().trimmed().toULongLong(&okAddr, 16);
    if (!okAddr)
    {
        setStatusText(tr("Invalid base address"), true);
        return;
    }

    const bool fullChipErase = m_eraseModeCombo->currentData().toBool();

    QJsonObject params;
    params.insert(QStringLiteral("path"), path);
    params.insert(QStringLiteral("base_address"), static_cast<qint64>(baseAddr));
    params.insert(QStringLiteral("verify"), m_verifyAfterCheck->isChecked());
    params.insert(QStringLiteral("reset_after"), m_resetAfterCheck->isChecked());
    params.insert(QStringLiteral("chip_erase"), fullChipErase);

    m_progressBar->setValue(0);
    setDapOperationBusy(true);
    appendLogLine(tr("Programming %1 @ 0x%2 (%3)...")
                      .arg(path)
                      .arg(baseAddr, 8, 16, QLatin1Char('0'))
                      .toUpper()
                      .arg(fullChipErase ? tr("Full Chip Erase") : tr("Sector Erase")));
    m_sidecar->sendRequest(QStringLiteral("program"), params,
                           [this](bool ok, const QJsonObject &, const QString &err) {
                               setDapOperationBusy(false);
                               m_progressBar->setValue(ok ? 100 : 0);
                               const QString msg = ok ? tr("Programming finished successfully.") : err;
                               setStatusText(msg, !ok);
                               appendLogLine(msg, !ok);
                           });
}

void DapPage::onVerifyClicked()
{
    const QString path = m_fwPathEdit->text().trimmed();
    if (path.isEmpty())
    {
        setStatusText(tr("Please select a firmware file first."), true);
        return;
    }
    bool okAddr = false;
    const quint64 baseAddr = m_baseAddrEdit->text().trimmed().toULongLong(&okAddr, 16);
    if (!okAddr)
    {
        setStatusText(tr("Invalid base address"), true);
        return;
    }

    const QString verifyDumpPath = tempWorkFile(QStringLiteral("dap_verify_dump.bin"));
    QFile::remove(verifyDumpPath);

    QJsonObject params;
    params.insert(QStringLiteral("path"), path);
    params.insert(QStringLiteral("base_address"), static_cast<qint64>(baseAddr));
    params.insert(QStringLiteral("dump_output_path"), verifyDumpPath);

    m_progressBar->setValue(0);
    setDapOperationBusy(true);
    m_sidecar->sendRequest(
        QStringLiteral("verify"),
        params,
        [this, verifyDumpPath, baseAddr](bool ok, const QJsonObject &res, const QString &err) {
            setDapOperationBusy(false);
            m_progressBar->setValue(ok ? 100 : 0);

            const uint64_t dumpBase =
                ok ? static_cast<uint64_t>(
                         jsonToInt64(res.value(QStringLiteral("flash_start")),
                                     static_cast<qint64>(m_connectedFlashStart)))
                   : (m_connectedFlashSize > 0 ? m_connectedFlashStart : baseAddr);
            loadChipDumpFile(verifyDumpPath, dumpBase, ok ? tr("Verify OK") : tr("Verify Mismatch"));

            const QString msg =
                ok ? tr("Verify PASSED (%1 firmware bytes vs %2 chip bytes).")
                         .arg(jsonToInt64(res.value(QStringLiteral("bytes_verified"))))
                         .arg(jsonToInt64(res.value(QStringLiteral("chip_bytes_read"))))
                   : err;
            setStatusText(msg, !ok);
            appendLogLine(msg, !ok);
        });
}

void DapPage::onReadFlashClicked()
{
    uint64_t flashStart = 0x08000000ULL;
    uint64_t flashSize = 64ULL * 1024ULL;
    uint64_t ramStart = 0x20000000ULL;
    uint64_t ramSize = 0ULL;
    const int idx = m_chipCombo->currentIndex();
    if (idx >= 0 && idx < m_targets.size())
    {
        flashStart = m_targets.at(idx).flashStart;
        if (m_targets.at(idx).flashSize > 0)
        {
            flashSize = m_targets.at(idx).flashSize;
        }
        ramStart = m_targets.at(idx).ramStart;
        ramSize = m_targets.at(idx).ramSize;
    }
    if (m_connectedFlashSize > 0)
    {
        flashStart = m_connectedFlashStart;
        flashSize = m_connectedFlashSize;
    }

    uint64_t initialAddr = flashStart;
    (void)DapFirmwareMerger::parseAddressOrLength(m_baseAddrEdit->text(), initialAddr);

    DapReadMemoryDialog dlg(flashStart, flashSize, ramStart, ramSize, initialAddr, this);
    if (dlg.exec() != QDialog::Accepted)
    {
        return;
    }

    const uint64_t readAddr = dlg.readAddress();
    const uint64_t readLen = dlg.readLengthBytes();
    const bool exportAfter = dlg.exportAfterRead();

    const QString dumpPath = tempWorkFile(QStringLiteral("dap_chip_readout.bin"));
    QJsonObject params;
    params.insert(QStringLiteral("address"), static_cast<qint64>(readAddr));
    params.insert(QStringLiteral("length"), static_cast<qint64>(readLen));
    params.insert(QStringLiteral("output_path"), dumpPath);

    m_progressBar->setValue(0);
    setDapOperationBusy(true);
    m_sidecar->sendRequest(
        QStringLiteral("read_flash"),
        params,
        [this, readAddr, dumpPath, exportAfter](bool ok, const QJsonObject &res, const QString &err) {
            setDapOperationBusy(false);
            m_progressBar->setValue(ok ? 100 : 0);
            if (ok)
            {
                loadChipDumpFile(dumpPath, readAddr, tr("Read"));
            }
            const QString addrHex = QStringLiteral("%1").arg(readAddr, 8, 16, QLatin1Char('0')).toUpper();
            const QString msg =
                ok ? tr("Read %1 bytes from 0x%2 into Chip Readout window.")
                         .arg(jsonToInt64(res.value(QStringLiteral("bytes_read"))))
                         .arg(addrHex)
                   : err;
            setStatusText(msg, !ok);
            appendLogLine(msg, !ok);
            if (ok && exportAfter)
            {
                onSaveReadoutClicked();
            }
        });
}

void DapPage::onMultiFirmwareClicked()
{
    uint64_t defaultBase = 0x08000000ULL;
    (void)DapFirmwareMerger::parseAddressOrLength(m_baseAddrEdit->text(), defaultBase);

    const QString mergedPath = tempWorkFile(QStringLiteral("dap_merged_firmware.srec"));
    DapMultiFirmwareDialog dlg(m_sidecar, defaultBase, m_targetConnected, mergedPath, this);
    if (dlg.exec() != QDialog::Accepted)
    {
        return;
    }

    loadFirmwareFile(dlg.mergedFilePath());
    if (dlg.resultAction() == DapMultiFirmwareDialog::ResultAction::ProgramMerged &&
        m_targetConnected)
    {
        onProgramClicked();
    }
}

void DapPage::onSaveReadoutClicked()
{
    if (m_chipDoc->isEmpty())
    {
        return;
    }
    const QString lastDir = AppConfig::instance().lastDir(QStringLiteral("dap"));
    const QString defaultSave = lastDir.isEmpty()
                                    ? QStringLiteral("target_flash.bin")
                                    : QDir(lastDir).filePath(QStringLiteral("target_flash.bin"));
    QString selectedFilter;
    QString outPath = QFileDialog::getSaveFileName(
        this,
        tr("Save Chip Readout"),
        defaultSave,
        tr("Binary File (*.bin);;Intel HEX (*.hex);;Motorola S-Record (*.srec *.s19 *.s28 *.s37 *.mot);;"
           "Motorola S19 (*.s19);;All Files (*.*)"),
        &selectedFilter);
    if (outPath.isEmpty())
    {
        return;
    }
    AppConfig::instance().setLastDirFromFile(QStringLiteral("dap"), outPath);
    if (QFileInfo(outPath).suffix().isEmpty())
    {
        if (selectedFilter.contains(QStringLiteral("(*.s19)")))
        {
            outPath += QStringLiteral(".s19");
        }
        else if (selectedFilter.contains(QStringLiteral("*.srec")))
        {
            outPath += QStringLiteral(".srec");
        }
        else if (selectedFilter.contains(QStringLiteral("*.hex")))
        {
            outPath += QStringLiteral(".hex");
        }
        else if (selectedFilter.contains(QStringLiteral("*.bin")))
        {
            outPath += QStringLiteral(".bin");
        }
    }
    QString err;
    if (!m_chipDoc->saveToFile(outPath, &err, static_cast<uint32_t>(m_chipBaseAddr)))
    {
        QMessageBox::warning(this, tr("Save Failed"), err);
        return;
    }
    const QString msg =
        tr("Saved %1 bytes to %2").arg(m_chipDoc->size()).arg(outPath);
    setStatusText(msg);
    appendLogLine(msg);
}

void DapPage::onResetRunClicked()
{
    QJsonObject params;
    params.insert(QStringLiteral("mode"), selectedResetModeKey());
    m_sidecar->sendRequest(QStringLiteral("reset_run"), params,
                           [this](bool ok, const QJsonObject &, const QString &err) {
                               const QString msg = ok ? tr("Target reset & running.") : err;
                               setStatusText(msg, !ok);
                               appendLogLine(msg, !ok);
                           });
}

void DapPage::appendLogLine(const QString &msg, bool isError)
{
    const QString ts = QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss"));
    const QString line = QStringLiteral("[%1] %2%3").arg(ts, isError ? QStringLiteral("[ERR] ") : QString(), msg);
    m_logEdit->appendPlainText(line);
}

void DapPage::setStatusText(const QString &text, bool isError)
{
    m_statusLabel->setText(text);
    const ThemePalette &pal = ThemeManager::instance().palette();
    m_statusLabel->setStyleSheet(
        isError ? QStringLiteral("color: %1; font-weight: 600;").arg(pal.danger.name())
                : QString());
}

} // namespace CherryLink
