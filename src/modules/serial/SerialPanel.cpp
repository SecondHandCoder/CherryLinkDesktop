#include "modules/serial/SerialPanel.h"

#include "app/ThemeManager.h"
#include "core/AppConfig.h"
#include "core/AppLog.h"
#include "core/DeviceManager.h"
#include "modules/serial/PrintfLogView.h"
#include "modules/serial/SerialController.h"
#include "modules/serial/SerialFileTransferDialog.h"
#include "modules/serial/SerialProtocolHelpers.h"
#include "modules/serial/SerialWaveformWidget.h"
#include "modules/serial/Vt100TerminalWidget.h"
#include "widgets/SvgIconHelper.h"

#include <QAbstractItemView>
#include <QAction>
#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QEvent>
#include <QFileDialog>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QIntValidator>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QSplitter>
#include <QStackedWidget>
#include <QStyle>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>

namespace CherryLink
{
namespace
{
constexpr int kMaxPausedBufferBytes = 4 * 1024 * 1024;

void populateLineEndingCombo(QComboBox *combo)
{
    combo->addItem(QStringLiteral("None"), static_cast<int>(SerialLineEnding::None));
    combo->addItem(QStringLiteral("\\n"), static_cast<int>(SerialLineEnding::Lf));
    combo->addItem(QStringLiteral("\\r\\n"), static_cast<int>(SerialLineEnding::CrLf));
    combo->addItem(QStringLiteral("\\r"), static_cast<int>(SerialLineEnding::Cr));
    combo->setCurrentIndex(2);
}

void populateChecksumCombo(QComboBox *combo)
{
    combo->addItem(QString(), static_cast<int>(SerialChecksumMode::None));
    combo->addItem(QString(), static_cast<int>(SerialChecksumMode::Crc16ModbusLe));
    combo->addItem(QString(), static_cast<int>(SerialChecksumMode::Crc16ModbusBe));
    combo->addItem(QString(), static_cast<int>(SerialChecksumMode::Sum8));
    combo->addItem(QString(), static_cast<int>(SerialChecksumMode::Xor8));
}
} // namespace

SerialPanel::SerialPanel(QWidget *parent)
    : QWidget(parent)
    , m_logBuffer(std::make_unique<SerialLogBuffer>(100000))
    , m_controller(new SerialController(this))
    , m_repeatTimer(new QTimer(this))
    , m_reconnectTimer(new QTimer(this))
{
    setMinimumSize(640, 420);

    auto *rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(16, 14, 16, 12);
    rootLayout->setSpacing(10);

    // 1. Page header + mode/encoding + Quick Cmds + Pop-out / Dock-in button
    auto *headerRow = new QHBoxLayout();
    headerRow->setSpacing(10);

    auto *titleCol = new QVBoxLayout();
    titleCol->setContentsMargins(0, 0, 0, 0);
    titleCol->setSpacing(2);
    m_titleLabel = new QLabel(this);
    m_titleLabel->setObjectName(QStringLiteral("PageTitle"));
    m_subtitleLabel = new QLabel(this);
    m_subtitleLabel->setObjectName(QStringLiteral("PageSubtitle"));
    titleCol->addWidget(m_titleLabel);
    titleCol->addWidget(m_subtitleLabel);

    m_modeCombo = new QComboBox(this);
    m_modeCombo->addItems({QString(), QString(), QString()});

    m_encodingCombo = new QComboBox(this);
    m_encodingCombo->addItems({QStringLiteral("UTF-8"),
                               QStringLiteral("GBK"),
                               QStringLiteral("ASCII"),
                               QStringLiteral("HEX")});

    m_quickCmdToggleBtn = new QPushButton(this);
    m_quickCmdToggleBtn->setCheckable(true);

    m_popoutBtn = new QPushButton(this);
    m_popoutBtn->setIconSize(QSize(16, 16));

    headerRow->addLayout(titleCol, 1);
    headerRow->addWidget(m_modeCombo);
    headerRow->addWidget(m_encodingCombo);
    headerRow->addWidget(m_quickCmdToggleBtn);
    headerRow->addWidget(m_popoutBtn);
    rootLayout->addLayout(headerRow);

    // 2. Port & serial parameter card (2 compact rows so 640px floating window never clips)
    m_connCard = new QFrame(this);
    m_connCard->setObjectName(QStringLiteral("CardPanel"));
    auto *connCardLayout = new QVBoxLayout(m_connCard);
    connCardLayout->setContentsMargins(12, 8, 12, 8);
    connCardLayout->setSpacing(6);

    auto *connRow1 = new QHBoxLayout();
    connRow1->setSpacing(6);

    m_portLabel = new QLabel(m_connCard);
    m_portCombo = new QComboBox(m_connCard);
    m_portCombo->setMinimumWidth(140);
    m_portCombo->setSizeAdjustPolicy(QComboBox::AdjustToContentsOnFirstShow);
    m_refreshBtn = new QPushButton(m_connCard);

    m_baudLabel = new QLabel(m_connCard);
    m_baudCombo = new QComboBox(m_connCard);
    m_baudCombo->setEditable(true);
    m_baudCombo->setMinimumWidth(92);
    m_baudCombo->addItems({QStringLiteral("115200"),
                           QStringLiteral("921600"),
                           QStringLiteral("1500000"),
                           QStringLiteral("2000000"),
                           QStringLiteral("4500000"),
                           QStringLiteral("9600")});
    if (auto *le = m_baudCombo->lineEdit())
    {
        le->setValidator(new QIntValidator(300, 12000000, le));
    }

    m_formatLabel = new QLabel(m_connCard);
    m_dataBitsCombo = new QComboBox(m_connCard);
    m_dataBitsCombo->addItem(QStringLiteral("8"), static_cast<int>(QSerialPort::Data8));
    m_dataBitsCombo->addItem(QStringLiteral("7"), static_cast<int>(QSerialPort::Data7));

    m_parityCombo = new QComboBox(m_connCard);
    m_parityCombo->addItem(QStringLiteral("None"), static_cast<int>(QSerialPort::NoParity));
    m_parityCombo->addItem(QStringLiteral("Odd"), static_cast<int>(QSerialPort::OddParity));
    m_parityCombo->addItem(QStringLiteral("Even"), static_cast<int>(QSerialPort::EvenParity));

    m_stopBitsCombo = new QComboBox(m_connCard);
    m_stopBitsCombo->addItem(QStringLiteral("1"), static_cast<int>(QSerialPort::OneStop));
    m_stopBitsCombo->addItem(QStringLiteral("1.5"), static_cast<int>(QSerialPort::OneAndHalfStop));
    m_stopBitsCombo->addItem(QStringLiteral("2"), static_cast<int>(QSerialPort::TwoStop));

    m_dtrCheck = new QCheckBox(QStringLiteral("DTR"), m_connCard);
    m_dtrCheck->setChecked(false);
    m_rtsCheck = new QCheckBox(QStringLiteral("RTS"), m_connCard);
    m_rtsCheck->setChecked(false);
    m_autoReconnectCheck = new QCheckBox(m_connCard);
    m_autoReconnectCheck->setChecked(true);

    connRow1->addWidget(m_portLabel);
    connRow1->addWidget(m_portCombo, 1);
    connRow1->addWidget(m_refreshBtn);
    connRow1->addWidget(m_baudLabel);
    connRow1->addWidget(m_baudCombo);
    connRow1->addWidget(m_formatLabel);
    connRow1->addWidget(m_dataBitsCombo);
    connRow1->addWidget(m_parityCombo);
    connRow1->addWidget(m_stopBitsCombo);
    connRow1->addWidget(m_dtrCheck);
    connRow1->addWidget(m_rtsCheck);
    connRow1->addWidget(m_autoReconnectCheck);
    connCardLayout->addLayout(connRow1);

    auto *connRow2 = new QHBoxLayout();
    connRow2->setSpacing(6);
    m_openBtn = new QPushButton(m_connCard);
    updateButtonStyle(m_openBtn, QStringLiteral("primary"));
    m_fileXferBtn = new QPushButton(m_connCard);
    m_fileXferBtn->setEnabled(false);
    m_pauseRxBtn = new QPushButton(m_connCard);
    m_pauseRxBtn->setCheckable(true);
    m_clearBtn = new QPushButton(m_connCard);
    m_saveBtn = new QPushButton(m_connCard);

    connRow2->addStretch(1);
    connRow2->addWidget(m_openBtn);
    connRow2->addWidget(m_fileXferBtn);
    connRow2->addWidget(m_pauseRxBtn);
    connRow2->addWidget(m_clearBtn);
    connRow2->addWidget(m_saveBtn);
    connCardLayout->addLayout(connRow2);
    rootLayout->addWidget(m_connCard);

    // 3. Main splitter: Printf/VT100/Waveform view + collapsible Quick Commands panel
    m_mainSplitter = new QSplitter(Qt::Horizontal, this);
    m_mainSplitter->setChildrenCollapsible(false);

    m_viewCard = new QFrame(m_mainSplitter);
    m_viewCard->setObjectName(QStringLiteral("CardPanel"));
    auto *cardLayout = new QVBoxLayout(m_viewCard);
    cardLayout->setContentsMargins(10, 8, 10, 10);
    cardLayout->setSpacing(8);

    // Sub-toolbar stacked between Printf / VT100 / Waveform controls
    m_toolbarStack = new QStackedWidget(m_viewCard);
    m_toolbarStack->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

    auto *printfToolbar = new QWidget(m_toolbarStack);
    auto *printfTbLayout = new QHBoxLayout(printfToolbar);
    printfTbLayout->setContentsMargins(0, 0, 0, 0);
    printfTbLayout->setSpacing(8);
    m_filterEdit = new QLineEdit(printfToolbar);
    m_filterEdit->setClearButtonEnabled(true);
    m_filterEdit->setMaximumWidth(280);
    m_filterCountLabel = new QLabel(printfToolbar);
    m_filterCountLabel->setObjectName(QStringLiteral("MutedLabel"));
    m_showTxCheck = new QCheckBox(printfToolbar);
    m_timestampCheck = new QCheckBox(printfToolbar);
    m_autoScrollCheck = new QCheckBox(printfToolbar);
    m_autoScrollCheck->setChecked(true);
    printfTbLayout->addWidget(m_filterEdit);
    printfTbLayout->addWidget(m_filterCountLabel);
    printfTbLayout->addStretch(1);
    printfTbLayout->addWidget(m_showTxCheck);
    printfTbLayout->addWidget(m_timestampCheck);
    printfTbLayout->addWidget(m_autoScrollCheck);

    auto *vtToolbar = new QWidget(m_toolbarStack);
    auto *vtTbLayout = new QHBoxLayout(vtToolbar);
    vtTbLayout->setContentsMargins(0, 0, 0, 0);
    vtTbLayout->setSpacing(10);
    m_localEchoCheck = new QCheckBox(vtToolbar);
    m_vtResetBtn = new QPushButton(vtToolbar);
    m_vtHintLabel = new QLabel(vtToolbar);
    m_vtHintLabel->setObjectName(QStringLiteral("MutedLabel"));
    vtTbLayout->addWidget(m_localEchoCheck);
    vtTbLayout->addWidget(m_vtResetBtn);
    vtTbLayout->addStretch(1);
    vtTbLayout->addWidget(m_vtHintLabel);

    auto *waveToolbar = new QWidget(m_toolbarStack);
    auto *waveTbLayout = new QHBoxLayout(waveToolbar);
    waveTbLayout->setContentsMargins(0, 0, 0, 0);
    waveTbLayout->setSpacing(8);
    m_waveProtoLabel = new QLabel(waveToolbar);
    m_waveProtoCombo = new QComboBox(waveToolbar);
    m_waveProtoCombo->addItem(QStringLiteral("FireWater (Text)"),
                              static_cast<int>(WaveformProtocol::FireWater));
    m_waveProtoCombo->addItem(QStringLiteral("JustFloat (Binary)"),
                              static_cast<int>(WaveformProtocol::JustFloat));
    m_wavePointsLabel = new QLabel(waveToolbar);
    m_wavePointsSpin = new QSpinBox(waveToolbar);
    m_wavePointsSpin->setRange(50, 10000);
    m_wavePointsSpin->setSingleStep(50);
    m_wavePointsSpin->setValue(500);
    m_waveAutoYCheck = new QCheckBox(waveToolbar);
    m_waveAutoYCheck->setChecked(true);
    m_waveCsvBtn = new QPushButton(waveToolbar);
    waveTbLayout->addWidget(m_waveProtoLabel);
    waveTbLayout->addWidget(m_waveProtoCombo);
    waveTbLayout->addWidget(m_wavePointsLabel);
    waveTbLayout->addWidget(m_wavePointsSpin);
    waveTbLayout->addWidget(m_waveAutoYCheck);
    waveTbLayout->addStretch(1);
    waveTbLayout->addWidget(m_waveCsvBtn);

    m_toolbarStack->addWidget(printfToolbar);
    m_toolbarStack->addWidget(vtToolbar);
    m_toolbarStack->addWidget(waveToolbar);
    cardLayout->addWidget(m_toolbarStack);

    // Framed viewport stack
    m_terminalFrame = new QFrame(m_viewCard);
    m_terminalFrame->setObjectName(QStringLiteral("TerminalFrame"));
    auto *termLayout = new QVBoxLayout(m_terminalFrame);
    termLayout->setContentsMargins(1, 1, 1, 1);
    termLayout->setSpacing(0);

    m_viewStack = new QStackedWidget(m_terminalFrame);
    m_printfView = new PrintfLogView(m_logBuffer.get(), m_viewStack);
    m_vt100View = new Vt100TerminalWidget(m_viewStack);
    m_waveformView = new SerialWaveformWidget(m_viewStack);
    m_viewStack->addWidget(m_printfView);
    m_viewStack->addWidget(m_vt100View);
    m_viewStack->addWidget(m_waveformView);
    termLayout->addWidget(m_viewStack, 1);

    cardLayout->addWidget(m_terminalFrame, 1);

    // Collapsible Quick Commands side panel
    m_quickCmdPanel = new QFrame(m_mainSplitter);
    m_quickCmdPanel->setObjectName(QStringLiteral("CardPanel"));
    m_quickCmdPanel->setMinimumWidth(260);
    auto *quickLayout = new QVBoxLayout(m_quickCmdPanel);
    quickLayout->setContentsMargins(10, 8, 10, 10);
    quickLayout->setSpacing(6);

    m_quickTitleLabel = new QLabel(m_quickCmdPanel);
    m_quickTitleLabel->setStyleSheet(QStringLiteral("font-weight: 600;"));
    quickLayout->addWidget(m_quickTitleLabel);

    m_quickTable = new QTableWidget(0, 3, m_quickCmdPanel);
    m_quickTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_quickTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_quickTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_quickTable->verticalHeader()->setVisible(false);
    m_quickTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Interactive);
    m_quickTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_quickTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_quickTable->setColumnWidth(0, 82);
    quickLayout->addWidget(m_quickTable, 1);

    m_quickNameEdit = new QLineEdit(m_quickCmdPanel);
    m_quickDataEdit = new QLineEdit(m_quickCmdPanel);
    quickLayout->addWidget(m_quickNameEdit);
    quickLayout->addWidget(m_quickDataEdit);

    auto *quickOptRow = new QHBoxLayout();
    quickOptRow->setSpacing(4);
    m_quickHexCheck = new QCheckBox(QStringLiteral("HEX"), m_quickCmdPanel);
    m_quickEndingCombo = new QComboBox(m_quickCmdPanel);
    populateLineEndingCombo(m_quickEndingCombo);
    m_quickChecksumCombo = new QComboBox(m_quickCmdPanel);
    populateChecksumCombo(m_quickChecksumCombo);
    quickOptRow->addWidget(m_quickHexCheck);
    quickOptRow->addWidget(m_quickEndingCombo);
    quickOptRow->addWidget(m_quickChecksumCombo, 1);
    quickLayout->addLayout(quickOptRow);

    auto *quickBtnRow = new QHBoxLayout();
    quickBtnRow->setSpacing(4);
    m_quickAddBtn = new QPushButton(m_quickCmdPanel);
    m_quickDelBtn = new QPushButton(m_quickCmdPanel);
    m_quickUpBtn = new QPushButton(QStringLiteral("↑"), m_quickCmdPanel);
    m_quickDownBtn = new QPushButton(QStringLiteral("↓"), m_quickCmdPanel);
    m_quickUpBtn->setMaximumWidth(32);
    m_quickDownBtn->setMaximumWidth(32);
    quickBtnRow->addWidget(m_quickAddBtn);
    quickBtnRow->addWidget(m_quickDelBtn);
    quickBtnRow->addStretch(1);
    quickBtnRow->addWidget(m_quickUpBtn);
    quickBtnRow->addWidget(m_quickDownBtn);
    quickLayout->addLayout(quickBtnRow);

    m_mainSplitter->addWidget(m_viewCard);
    m_mainSplitter->addWidget(m_quickCmdPanel);
    m_mainSplitter->setStretchFactor(0, 1);
    m_mainSplitter->setStretchFactor(1, 0);
    m_mainSplitter->setSizes({760, 290});
    rootLayout->addWidget(m_mainSplitter, 1);

    // 4. Transmit card (Display & Waveform Mode)
    m_sendCard = new QFrame(this);
    m_sendCard->setObjectName(QStringLiteral("CardPanel"));
    auto *sendLayout = new QHBoxLayout(m_sendCard);
    sendLayout->setContentsMargins(12, 8, 12, 8);
    sendLayout->setSpacing(6);

    m_sendEdit = new QLineEdit(m_sendCard);
    m_sendEdit->setClearButtonEnabled(true);
    m_sendEdit->setContextMenuPolicy(Qt::CustomContextMenu);
    m_sendEdit->installEventFilter(this);
    m_clearHistoryBtn = new QPushButton(m_sendCard);
    m_clearHistoryBtn->setProperty("variant", QStringLiteral("ghost"));
    m_hexSendCheck = new QCheckBox(m_sendCard);
    m_lineEndingCombo = new QComboBox(m_sendCard);
    populateLineEndingCombo(m_lineEndingCombo);
    m_checksumCombo = new QComboBox(m_sendCard);
    populateChecksumCombo(m_checksumCombo);

    m_repeatCheck = new QCheckBox(m_sendCard);
    m_repeatSpin = new QSpinBox(m_sendCard);
    m_repeatSpin->setRange(10, 60000);
    m_repeatSpin->setSingleStep(100);
    m_repeatSpin->setValue(1000);
    m_repeatSpin->setSuffix(QStringLiteral(" ms"));
    m_repeatSpin->setFixedWidth(98);

    m_sendBtn = new QPushButton(m_sendCard);
    updateButtonStyle(m_sendBtn, QStringLiteral("primary"));

    sendLayout->addWidget(m_sendEdit, 1);
    sendLayout->addWidget(m_clearHistoryBtn);
    sendLayout->addWidget(m_hexSendCheck);
    sendLayout->addWidget(m_lineEndingCombo);
    sendLayout->addWidget(m_checksumCombo);
    sendLayout->addWidget(m_repeatCheck);
    sendLayout->addWidget(m_repeatSpin);
    sendLayout->addWidget(m_sendBtn);
    rootLayout->addWidget(m_sendCard);

    // 5. Compact bottom status & stats bar
    auto *statsRow = new QHBoxLayout();
    statsRow->setContentsMargins(2, 0, 2, 0);
    statsRow->setSpacing(10);
    m_statusLabel = new QLabel(this);
    m_statusLabel->setObjectName(QStringLiteral("MutedLabel"));
    m_statsLabel = new QLabel(this);
    m_statsLabel->setObjectName(QStringLiteral("SerialStatsLabel"));
    m_resetStatsBtn = new QPushButton(this);
    m_resetStatsBtn->setProperty("variant", QStringLiteral("ghost"));
    statsRow->addWidget(m_statusLabel, 1);
    statsRow->addWidget(m_statsLabel);
    statsRow->addWidget(m_resetStatsBtn);
    rootLayout->addLayout(statsRow);

    // Restore persisted user preferences
    auto &cfg = AppConfig::instance();
    m_baudCombo->setCurrentText(QString::number(cfg.serialBaudRate()));
    const int fmtPack = cfg.serialFormatIndex();
    m_dataBitsCombo->setCurrentIndex(qBound(0, (fmtPack >> 8) & 0xF, m_dataBitsCombo->count() - 1));
    m_parityCombo->setCurrentIndex(qBound(0, (fmtPack >> 4) & 0xF, m_parityCombo->count() - 1));
    m_stopBitsCombo->setCurrentIndex(qBound(0, fmtPack & 0xF, m_stopBitsCombo->count() - 1));
    m_modeCombo->setCurrentIndex(qBound(0, cfg.serialDisplayMode(), 2));
    m_encodingCombo->setCurrentIndex(cfg.serialEncoding());
    m_showTxCheck->setChecked(cfg.serialShowTx());
    m_logBuffer->setShowTx(cfg.serialShowTx());
    m_timestampCheck->setChecked(cfg.serialTimestamps());
    m_printfView->setShowTimestamp(cfg.serialTimestamps());
    m_logBuffer->setEncoding(static_cast<SerialEncoding>(cfg.serialEncoding()));
    m_hexSendCheck->setChecked(cfg.serialHexSend());
    m_lineEndingCombo->setEnabled(!m_hexSendCheck->isChecked());
    m_lineEndingCombo->setCurrentIndex(qBound(0, cfg.serialLineEnding(), m_lineEndingCombo->count() - 1));
    m_checksumCombo->setCurrentIndex(qBound(0, cfg.serialChecksumMode(), m_checksumCombo->count() - 1));
    m_waveProtoCombo->setCurrentIndex(qBound(0, cfg.serialWaveformProtocol(), m_waveProtoCombo->count() - 1));
    m_waveformView->setProtocol(static_cast<WaveformProtocol>(m_waveProtoCombo->currentData().toInt()));
    m_wavePointsSpin->setValue(qBound(100, cfg.serialWaveformWindow(), 10000));
    m_waveformView->setWindowPoints(m_wavePointsSpin->value());

    QSettings serialSettings(QStringLiteral("SecondHandCoder"), QStringLiteral("CherryLinkDesktop"));
    const bool showQuick = serialSettings.value(QStringLiteral("Serial/QuickCmdVisible"), false).toBool();
    m_quickCmdToggleBtn->setChecked(showQuick);
    m_quickCmdPanel->setVisible(showQuick);
    m_autoReconnectCheck->setChecked(
        serialSettings.value(QStringLiteral("Serial/AutoReconnect"), true).toBool());

    m_reconnectTimer->setInterval(600);
    connect(m_reconnectTimer, &QTimer::timeout, this, &SerialPanel::onReconnectTimerTick);

    // Signals wiring
    connect(m_popoutBtn, &QPushButton::clicked, this, &SerialPanel::popoutToggleRequested);
    connect(m_quickCmdToggleBtn, &QPushButton::toggled, this, [this](bool visible) {
        m_quickCmdPanel->setVisible(visible);
        QSettings s(QStringLiteral("SecondHandCoder"), QStringLiteral("CherryLinkDesktop"));
        s.setValue(QStringLiteral("Serial/QuickCmdVisible"), visible);
    });
    connect(m_autoReconnectCheck, &QCheckBox::toggled, this, [this](bool enabled) {
        QSettings s(QStringLiteral("SecondHandCoder"), QStringLiteral("CherryLinkDesktop"));
        s.setValue(QStringLiteral("Serial/AutoReconnect"), enabled);
        if (!enabled)
        {
            cancelPendingReconnect();
        }
    });
    connect(m_refreshBtn, &QPushButton::clicked, this, &SerialPanel::refreshPorts);
    connect(m_openBtn, &QPushButton::clicked, this, &SerialPanel::togglePortOpen);
    connect(m_fileXferBtn, &QPushButton::clicked, this, &SerialPanel::openFileTransferDialog);
    connect(m_pauseRxBtn, &QPushButton::toggled, this, &SerialPanel::toggleRxPaused);
    connect(m_clearBtn, &QPushButton::clicked, this, &SerialPanel::clearCurrentView);
    connect(m_saveBtn, &QPushButton::clicked, this, &SerialPanel::saveLogToFile);
    connect(m_modeCombo,
            qOverload<int>(&QComboBox::currentIndexChanged),
            this,
            &SerialPanel::onModeChanged);
    connect(m_encodingCombo,
            qOverload<int>(&QComboBox::currentIndexChanged),
            this,
            &SerialPanel::onEncodingChanged);
    connect(m_baudCombo, &QComboBox::currentTextChanged, this, [](const QString &txt) {
        bool ok = false;
        const int baud = txt.toInt(&ok);
        if (ok && baud >= 300)
        {
            AppConfig::instance().setSerialBaudRate(baud);
        }
    });
    auto saveFmt = [this]() {
        const int pack = ((m_dataBitsCombo->currentIndex() & 0xF) << 8) |
                         ((m_parityCombo->currentIndex() & 0xF) << 4) |
                         (m_stopBitsCombo->currentIndex() & 0xF);
        AppConfig::instance().setSerialFormatIndex(pack);
    };
    connect(m_dataBitsCombo, qOverload<int>(&QComboBox::currentIndexChanged), this, [saveFmt](int) {
        saveFmt();
    });
    connect(m_parityCombo, qOverload<int>(&QComboBox::currentIndexChanged), this, [saveFmt](int) {
        saveFmt();
    });
    connect(m_stopBitsCombo, qOverload<int>(&QComboBox::currentIndexChanged), this, [saveFmt](int) {
        saveFmt();
    });

    connect(m_dtrCheck, &QCheckBox::toggled, m_controller, &SerialController::setDtr);
    connect(m_rtsCheck, &QCheckBox::toggled, m_controller, &SerialController::setRts);

    connect(m_filterEdit, &QLineEdit::textChanged, this, &SerialPanel::updateFilterText);
    connect(m_showTxCheck, &QCheckBox::toggled, this, [this](bool show) {
        AppConfig::instance().setSerialShowTx(show);
        m_logBuffer->setShowTx(show);
        m_printfView->resetView();
        updateFilterStatsLabel();
    });
    connect(m_timestampCheck, &QCheckBox::toggled, this, [this](bool show) {
        AppConfig::instance().setSerialTimestamps(show);
        m_printfView->setShowTimestamp(show);
    });
    connect(m_autoScrollCheck, &QCheckBox::toggled, m_printfView, &PrintfLogView::setAutoScroll);
    connect(m_printfView, &PrintfLogView::autoScrollChanged, this, [this](bool enabled) {
        m_autoScrollCheck->blockSignals(true);
        m_autoScrollCheck->setChecked(enabled);
        m_autoScrollCheck->blockSignals(false);
    });
    connect(m_printfView, &PrintfLogView::clearRequested, this, &SerialPanel::clearCurrentView);

    connect(m_localEchoCheck, &QCheckBox::toggled, m_vt100View, &Vt100TerminalWidget::setLocalEcho);
    connect(m_vtResetBtn, &QPushButton::clicked, m_vt100View, &Vt100TerminalWidget::resetTerminal);
    connect(m_vt100View,
            &Vt100TerminalWidget::rawInputGenerated,
            m_controller,
            &SerialController::sendData);

    // Waveform toolbar signals
    connect(m_waveProtoCombo, qOverload<int>(&QComboBox::currentIndexChanged), this,
            [this](int idx) {
                AppConfig::instance().setSerialWaveformProtocol(idx);
                m_waveformView->setProtocol(
                    static_cast<WaveformProtocol>(m_waveProtoCombo->currentData().toInt()));
            });
    connect(m_wavePointsSpin, qOverload<int>(&QSpinBox::valueChanged), this, [this](int pts) {
        AppConfig::instance().setSerialWaveformWindow(pts);
        m_waveformView->setWindowPoints(pts);
    });
    connect(m_waveAutoYCheck, &QCheckBox::toggled, m_waveformView,
            &SerialWaveformWidget::setAutoScaleY);
    connect(m_waveformView, &SerialWaveformWidget::autoScaleYChanged, this, [this](bool enabled) {
        m_waveAutoYCheck->blockSignals(true);
        m_waveAutoYCheck->setChecked(enabled);
        m_waveAutoYCheck->blockSignals(false);
    });
    connect(m_waveCsvBtn, &QPushButton::clicked, this, &SerialPanel::onExportWaveformCsv);

    // Quick Commands signals
    connect(m_quickHexCheck, &QCheckBox::toggled, this, [this](bool hex) {
        m_quickEndingCombo->setEnabled(!hex);
    });
    connect(m_quickTable, &QTableWidget::currentCellChanged, this,
            [this](int row, int, int, int) {
                if (row >= 0 && row < m_quickCommands.size())
                {
                    const QuickCommandItem &it = m_quickCommands.at(row);
                    m_quickNameEdit->setText(it.name);
                    m_quickDataEdit->setText(it.payload);
                    m_quickHexCheck->setChecked(it.hexMode);
                    const int endIdx = m_quickEndingCombo->findData(static_cast<int>(it.lineEnding));
                    if (endIdx >= 0)
                    {
                        m_quickEndingCombo->setCurrentIndex(endIdx);
                    }
                    const int crcIdx = m_quickChecksumCombo->findData(static_cast<int>(it.checksum));
                    if (crcIdx >= 0)
                    {
                        m_quickChecksumCombo->setCurrentIndex(crcIdx);
                    }
                }
            });
    connect(m_quickTable, &QTableWidget::cellDoubleClicked, this,
            [this](int row, int) { sendQuickCommandAt(row); });
    connect(m_quickAddBtn, &QPushButton::clicked, this, [this]() {
        const QString dataStr = m_quickDataEdit->text();
        if (dataStr.trimmed().isEmpty())
        {
            return;
        }
        QuickCommandItem item;
        item.name = m_quickNameEdit->text().trimmed();
        if (item.name.isEmpty())
        {
            item.name = dataStr.trimmed().left(14);
        }
        item.payload = dataStr;
        item.hexMode = m_quickHexCheck->isChecked();
        item.lineEnding =
            static_cast<SerialLineEnding>(m_quickEndingCombo->currentData().toInt());
        item.checksum =
            static_cast<SerialChecksumMode>(m_quickChecksumCombo->currentData().toInt());

        int selRow = m_quickTable->currentRow();
        if (selRow >= 0 && selRow < m_quickCommands.size() &&
            m_quickCommands.at(selRow).name == item.name)
        {
            m_quickCommands[selRow] = item;
        }
        else
        {
            m_quickCommands.push_back(item);
            selRow = m_quickCommands.size() - 1;
        }
        saveQuickCommands();
        refreshQuickCommandsTable(selRow);
    });
    connect(m_quickDelBtn, &QPushButton::clicked, this, [this]() {
        const int row = m_quickTable->currentRow();
        if (row >= 0 && row < m_quickCommands.size())
        {
            m_quickCommands.removeAt(row);
            saveQuickCommands();
            refreshQuickCommandsTable(qMin(row, static_cast<int>(m_quickCommands.size()) - 1));
        }
    });
    connect(m_quickUpBtn, &QPushButton::clicked, this, [this]() {
        const int row = m_quickTable->currentRow();
        if (row > 0 && row < m_quickCommands.size())
        {
            m_quickCommands.swapItemsAt(row, row - 1);
            saveQuickCommands();
            refreshQuickCommandsTable(row - 1);
        }
    });
    connect(m_quickDownBtn, &QPushButton::clicked, this, [this]() {
        const int row = m_quickTable->currentRow();
        if (row >= 0 && row + 1 < m_quickCommands.size())
        {
            m_quickCommands.swapItemsAt(row, row + 1);
            saveQuickCommands();
            refreshQuickCommandsTable(row + 1);
        }
    });

    connect(m_sendBtn, &QPushButton::clicked, this, &SerialPanel::sendManualInput);
    connect(m_sendEdit, &QLineEdit::returnPressed, this, &SerialPanel::sendManualInput);
    connect(m_clearHistoryBtn, &QPushButton::clicked, this, &SerialPanel::clearTxHistory);
    connect(m_sendEdit,
            &QLineEdit::customContextMenuRequested,
            this,
            [this](const QPoint &pos) {
                QMenu *menu = m_sendEdit->createStandardContextMenu();
                menu->addSeparator();
                QAction *clearAct = menu->addAction(tr("Clear Command History"));
                clearAct->setEnabled(!m_txHistory.isEmpty());
                connect(clearAct, &QAction::triggered, this, &SerialPanel::clearTxHistory);
                menu->exec(m_sendEdit->mapToGlobal(pos));
                menu->deleteLater();
            });
    connect(m_hexSendCheck, &QCheckBox::toggled, this, [this](bool hex) {
        m_lineEndingCombo->setEnabled(!hex);
        AppConfig::instance().setSerialHexSend(hex);
    });
    connect(m_lineEndingCombo, qOverload<int>(&QComboBox::currentIndexChanged), this, [](int idx) {
        AppConfig::instance().setSerialLineEnding(idx);
    });
    connect(m_checksumCombo, qOverload<int>(&QComboBox::currentIndexChanged), this, [](int idx) {
        AppConfig::instance().setSerialChecksumMode(idx);
    });
    connect(m_repeatCheck, &QCheckBox::toggled, this, [this](bool active) {
        if (!active)
        {
            stopRepeatSending();
        }
    });
    connect(m_repeatSpin, qOverload<int>(&QSpinBox::valueChanged), this, [this](int ms) {
        if (m_repeatTimer->isActive())
        {
            m_repeatTimer->setInterval(ms);
        }
    });
    connect(m_repeatTimer, &QTimer::timeout, this, [this]() {
        if (!sendManualInputOnce())
        {
            stopRepeatSending();
        }
    });
    connect(m_resetStatsBtn, &QPushButton::clicked, m_controller, &SerialController::resetCounters);

    connect(m_controller, &SerialController::dataReceived, this, &SerialPanel::onDataReceived);
    connect(m_controller,
            &SerialController::connectionChanged,
            this,
            &SerialPanel::onConnectionChanged);
    connect(m_controller, &SerialController::errorOccurred, this, &SerialPanel::onSerialError);
    connect(m_controller, &SerialController::statsUpdated, this, &SerialPanel::onStatsUpdated);

    connect(&DeviceManager::instance(), &DeviceManager::deviceIdentityChanged, this, [this]() {
        if (!m_portOpen)
        {
            refreshPorts();
        }
    });
    connect(&DeviceManager::instance(),
            &DeviceManager::stateChanged,
            this,
            [this](DeviceState st, PinoutMode) {
                if (!m_portOpen && (st == DeviceState::Idle || st == DeviceState::Disconnected))
                {
                    refreshPorts();
                }
            });

    connect(&ThemeManager::instance(), &ThemeManager::themeChanged, this, [this]() {
        refreshIcons();
    });

    loadQuickCommands();
    refreshQuickCommandsTable();
    onModeChanged(m_modeCombo->currentIndex());
    retranslateUi();
    refreshIcons();
    refreshPorts();
    updateFilterStatsLabel();
    updateStatsText(0, 0, 0.0);
    setStatusMessage(tr("Port closed"));
}

SerialPanel::~SerialPanel()
{
    m_repeatTimer->stop();
    m_reconnectTimer->stop();
}

void SerialPanel::setFloating(bool floating)
{
    m_floating = floating;
    retranslateUi();
    refreshIcons();
}

void SerialPanel::changeEvent(QEvent *event)
{
    if (event && event->type() == QEvent::LanguageChange)
    {
        retranslateUi();
    }
    QWidget::changeEvent(event);
}

bool SerialPanel::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_sendEdit && event && event->type() == QEvent::KeyPress && !m_txHistory.isEmpty())
    {
        auto *ke = static_cast<QKeyEvent *>(event);
        if (ke->key() == Qt::Key_Up)
        {
            if (m_txHistoryPos < 0)
            {
                m_txHistoryPos = m_txHistory.size() - 1;
            }
            else if (m_txHistoryPos > 0)
            {
                --m_txHistoryPos;
            }
            m_sendEdit->setText(m_txHistory.at(m_txHistoryPos));
            return true;
        }
        if (ke->key() == Qt::Key_Down)
        {
            if (m_txHistoryPos >= 0 && m_txHistoryPos + 1 < m_txHistory.size())
            {
                ++m_txHistoryPos;
                m_sendEdit->setText(m_txHistory.at(m_txHistoryPos));
            }
            else
            {
                m_txHistoryPos = -1;
                m_sendEdit->clear();
            }
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void SerialPanel::refreshPorts()
{
    const QString prevPort = m_portCombo->currentData().toString();
    const QString savedPort = AppConfig::instance().serialLastPort();
    const QString activeUid = DeviceManager::instance().currentIdentity().serialNumber;
    const QVector<SerialPortDescriptor> ports = SerialController::enumeratePorts(activeUid);

    m_portCombo->clear();
    int selectedIdx = 0;
    bool matchedActive = false;
    for (int i = 0; i < ports.size(); ++i)
    {
        const SerialPortDescriptor &p = ports.at(i);
        QString label = p.portName;
        if (p.matchesActiveDevice)
        {
            label += QStringLiteral(" [CherryLink]");
        }
        else if (p.isCherryLink)
        {
            label += QStringLiteral(" [CherryLink CDC]");
        }
        else if (!p.description.isEmpty())
        {
            label += QStringLiteral(" - %1").arg(p.description.left(24));
        }

        m_portCombo->addItem(label, p.portName);
        const QString tip = QStringLiteral("%1\nVID: %2  PID: %3\nSN: %4")
                                .arg(p.description.isEmpty() ? p.portName : p.description,
                                     QStringLiteral("0x%1").arg(p.vid, 4, 16, QLatin1Char('0')).toUpper(),
                                     QStringLiteral("0x%1").arg(p.pid, 4, 16, QLatin1Char('0')).toUpper(),
                                     p.serialNumber.isEmpty() ? QStringLiteral("-") : p.serialNumber);
        m_portCombo->setItemData(i, tip, Qt::ToolTipRole);

        if (p.matchesActiveDevice)
        {
            selectedIdx = i;
            matchedActive = true;
        }
        else if (!matchedActive && !prevPort.isEmpty() && p.portName == prevPort)
        {
            selectedIdx = i;
        }
        else if (!matchedActive && prevPort.isEmpty() && !savedPort.isEmpty() &&
                 p.portName == savedPort)
        {
            selectedIdx = i;
        }
    }

    if (m_portCombo->count() > 0)
    {
        m_portCombo->setCurrentIndex(selectedIdx);
    }
}

void SerialPanel::togglePortOpen()
{
    if (m_portOpen)
    {
        m_userRequestedClose = true;
        cancelPendingReconnect();
        stopRepeatSending();
        m_repeatCheck->setChecked(false);
        m_controller->closePort();
        return;
    }

    if (m_waitingReconnect)
    {
        m_userRequestedClose = true;
        cancelPendingReconnect();
        setStatusMessage(tr("Port closed"));
        return;
    }

    const QString portName = m_portCombo->currentData().toString();
    if (portName.isEmpty())
    {
        setStatusMessage(tr("No serial port available"), true);
        return;
    }

    bool ok = false;
    qint32 baud = m_baudCombo->currentText().trimmed().toInt(&ok);
    if (!ok || baud < 300)
    {
        baud = 115200;
        m_baudCombo->setCurrentText(QStringLiteral("115200"));
    }
    AppConfig::instance().setSerialBaudRate(baud);
    AppConfig::instance().setSerialLastPort(portName);

    SerialSettings settings;
    settings.portName = portName;
    settings.baudRate = baud;
    settings.dataBits =
        static_cast<QSerialPort::DataBits>(m_dataBitsCombo->currentData().toInt());
    settings.parity = static_cast<QSerialPort::Parity>(m_parityCombo->currentData().toInt());
    settings.stopBits =
        static_cast<QSerialPort::StopBits>(m_stopBitsCombo->currentData().toInt());
    settings.dtr = m_dtrCheck->isChecked();
    settings.rts = m_rtsCheck->isChecked();

    m_userRequestedClose = false;
    m_lastOpenSettings = settings;
    setStatusMessage(tr("Opening %1...").arg(portName));
    m_controller->openPort(settings);
}

void SerialPanel::onModeChanged(int index)
{
    const int safeIdx = qBound(0, index, 2);
    const bool vtMode = (safeIdx == static_cast<int>(SerialDisplayMode::Vt100Mode));
    const bool waveMode = (safeIdx == static_cast<int>(SerialDisplayMode::WaveformMode));
    AppConfig::instance().setSerialDisplayMode(safeIdx);

    m_toolbarStack->setCurrentIndex(safeIdx);
    m_viewStack->setCurrentIndex(safeIdx);
    m_encodingCombo->setEnabled(!vtMode && !waveMode);
    m_sendCard->setVisible(!vtMode);
    if (vtMode)
    {
        stopRepeatSending();
        m_repeatCheck->setChecked(false);
        m_vt100View->setFocus();
    }
}

void SerialPanel::onEncodingChanged(int index)
{
    AppConfig::instance().setSerialEncoding(index);
    m_logBuffer->setEncoding(static_cast<SerialEncoding>(index));
    m_printfView->notifyBufferUpdated();
    updateFilterStatsLabel();
}

void SerialPanel::onDataReceived(const QByteArray &chunk)
{
    if (m_fileTransferActive)
    {
        return;
    }
    if (m_rxPaused)
    {
        if (m_pausedRxBuffer.size() < kMaxPausedBufferBytes)
        {
            const int avail = kMaxPausedBufferBytes - m_pausedRxBuffer.size();
            const int take = qMin(avail, chunk.size());
            m_pausedRxBuffer.append(chunk.constData(), take);
            if (take < chunk.size())
            {
                m_pausedDroppedBytes += static_cast<quint64>(chunk.size() - take);
            }
        }
        else
        {
            m_pausedDroppedBytes += static_cast<quint64>(chunk.size());
        }
        setStatusMessage(tr("RX paused (%1 buffered)")
                             .arg(formatByteCount(static_cast<quint64>(m_pausedRxBuffer.size()))));
        return;
    }

    const qint64 ts = QDateTime::currentMSecsSinceEpoch();
    m_logBuffer->appendBytes(chunk, ts);
    m_vt100View->feedData(chunk);

    const int curIdx = m_viewStack->currentIndex();
    if (curIdx == 0)
    {
        m_printfView->notifyBufferUpdated();
        updateFilterStatsLabel();
    }
    else if (curIdx == 2)
    {
        m_waveformView->feedData(chunk);
    }
}

void SerialPanel::toggleRxPaused(bool paused)
{
    m_rxPaused = paused;
    updateButtonStyle(m_pauseRxBtn, paused ? QStringLiteral("warning") : QString());
    m_pauseRxBtn->setText(paused ? tr("Resume RX") : tr("Pause RX"));
    m_waveformView->setPaused(paused);

    if (paused)
    {
        m_pausedRxBuffer.clear();
        m_pausedDroppedBytes = 0;
        setStatusMessage(tr("RX paused (display frozen)"));
        return;
    }

    if (!m_pausedRxBuffer.isEmpty())
    {
        const qint64 ts = QDateTime::currentMSecsSinceEpoch();
        m_logBuffer->appendBytes(m_pausedRxBuffer, ts);
        m_vt100View->feedData(m_pausedRxBuffer);
        if (m_viewStack->currentIndex() == 0)
        {
            m_printfView->notifyBufferUpdated();
            updateFilterStatsLabel();
        }
        else if (m_viewStack->currentIndex() == 2)
        {
            m_waveformView->feedData(m_pausedRxBuffer);
        }
        m_pausedRxBuffer.clear();
        m_pausedDroppedBytes = 0;
    }
    setStatusMessage(tr("RX resumed"));
}

void SerialPanel::clearTxHistory()
{
    m_txHistory.clear();
    m_txHistoryPos = -1;
    updateHistoryButtonState();
    setStatusMessage(tr("Cleared TX command history"));
}

void SerialPanel::updateHistoryButtonState()
{
    if (m_clearHistoryBtn)
    {
        m_clearHistoryBtn->setEnabled(!m_txHistory.isEmpty());
        m_clearHistoryBtn->setToolTip(
            tr("Clear TX command history (%1)").arg(m_txHistory.size()));
    }
}

void SerialPanel::onConnectionChanged(bool open, const QString &portName, const QString &detail)
{
    m_portOpen = open;
    m_portCombo->setEnabled(!open && !m_waitingReconnect);
    m_refreshBtn->setEnabled(!open);
    m_baudCombo->setEnabled(!open);
    m_dataBitsCombo->setEnabled(!open);
    m_parityCombo->setEnabled(!open);
    m_stopBitsCombo->setEnabled(!open);
    m_fileXferBtn->setEnabled(open && !m_fileTransferActive);

    if (open)
    {
        m_wasConnectedOnce = true;
        m_userRequestedClose = false;
        m_waitingReconnect = false;
        m_reconnectTimer->stop();
        updateButtonStyle(m_openBtn, QStringLiteral("danger"));
        m_openBtn->setText(tr("Close"));

        setStatusMessage(tr("Connected to %1 (%2)").arg(portName, detail));
        AppLog::instance().info(QStringLiteral("Serial"),
                                QStringLiteral("Opened %1 @ %2").arg(portName, detail));
    }
    else
    {
        stopRepeatSending();
        m_repeatCheck->setChecked(false);
        if (!m_userRequestedClose && m_wasConnectedOnce && m_autoReconnectCheck->isChecked() &&
            !m_lastOpenSettings.portName.isEmpty())
        {
            m_waitingReconnect = true;
            m_portCombo->setEnabled(false);
            updateButtonStyle(m_openBtn, QStringLiteral("warning"));
            m_openBtn->setText(tr("Cancel Reconnect"));
            setStatusMessage(tr("Waiting for %1 to reconnect...").arg(m_lastOpenSettings.portName));
            if (!m_reconnectTimer->isActive())
            {
                m_reconnectTimer->start();
            }
        }
        else
        {
            m_waitingReconnect = false;
            m_reconnectTimer->stop();
            m_portCombo->setEnabled(true);
            updateButtonStyle(m_openBtn, QStringLiteral("primary"));
            m_openBtn->setText(tr("Open"));
            if (detail.isEmpty())
            {
                setStatusMessage(tr("Port closed"));
            }
        }
        AppLog::instance().info(QStringLiteral("Serial"), QStringLiteral("Serial port closed."));
    }
}

void SerialPanel::cancelPendingReconnect()
{
    if (!m_waitingReconnect && !m_reconnectTimer->isActive())
    {
        return;
    }
    m_waitingReconnect = false;
    m_reconnectTimer->stop();
    m_portCombo->setEnabled(!m_portOpen);
    updateButtonStyle(m_openBtn, m_portOpen ? QStringLiteral("danger") : QStringLiteral("primary"));
    m_openBtn->setText(m_portOpen ? tr("Close") : tr("Open"));
}

void SerialPanel::onReconnectTimerTick()
{
    if (!m_waitingReconnect || m_portOpen || m_lastOpenSettings.portName.isEmpty())
    {
        m_reconnectTimer->stop();
        return;
    }
    const QVector<SerialPortDescriptor> ports =
        SerialController::enumeratePorts(DeviceManager::instance().currentIdentity().serialNumber);
    for (const SerialPortDescriptor &p : ports)
    {
        if (p.portName == m_lastOpenSettings.portName)
        {
            m_reconnectTimer->stop();
            setStatusMessage(tr("Reconnecting %1...").arg(m_lastOpenSettings.portName));
            m_controller->openPort(m_lastOpenSettings);
            return;
        }
    }
}

void SerialPanel::openFileTransferDialog()
{
    if (!m_portOpen)
    {
        setStatusMessage(tr("Open a serial port before starting file transfer."), true);
        return;
    }
    stopRepeatSending();
    m_repeatCheck->setChecked(false);
    SerialFileTransferDialog dlg(m_controller, this);
    connect(&dlg, &SerialFileTransferDialog::transferActiveChanged, this, [this](bool active) {
        m_fileTransferActive = active;
        m_fileXferBtn->setEnabled(m_portOpen && !active);
    });
    dlg.exec();
    m_fileTransferActive = false;
    m_fileXferBtn->setEnabled(m_portOpen);
}

void SerialPanel::onExportWaveformCsv()
{
    const QString initDir = AppConfig::instance().lastDir(QStringLiteral("serial"));
    const QString defaultName =
        QStringLiteral("cherrylink_wave_%1.csv")
            .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmmss")));
    const QString defPath = initDir.isEmpty() ? defaultName : QDir(initDir).filePath(defaultName);
    const QString path = QFileDialog::getSaveFileName(
        this, tr("Export Waveform CSV"), defPath,
        tr("CSV Files (*.csv);;All Files (*.*)"));
    if (path.isEmpty())
    {
        return;
    }
    AppConfig::instance().setLastDirFromFile(QStringLiteral("serial"), path);
    QString err;
    if (m_waveformView->exportCsv(path, &err))
    {
        setStatusMessage(tr("Exported waveform CSV to %1").arg(path));
    }
    else
    {
        setStatusMessage(tr("Failed to export CSV: %1").arg(err), true);
    }
}

void SerialPanel::onSerialError(const QString &message)
{
    setStatusMessage(message, true);
    AppLog::instance().warning(QStringLiteral("Serial"), message);
}

void SerialPanel::onStatsUpdated(quint64 rxTotal, quint64 txTotal, double rxBytesPerSec)
{
    updateStatsText(rxTotal, txTotal, rxBytesPerSec);
}

void SerialPanel::stopRepeatSending()
{
    if (m_repeatTimer->isActive())
    {
        m_repeatTimer->stop();
        if (m_portOpen)
        {
            setStatusMessage(tr("Timed send stopped"));
        }
    }
    updateButtonStyle(m_sendBtn, QStringLiteral("primary"));
    m_sendBtn->setText(tr("Send"));
}

bool SerialPanel::buildPayloadBytes(const QString &text, bool hexMode, SerialLineEnding ending,
                                    SerialChecksumMode checksum, QByteArray &outBytes,
                                    QString &errOut) const
{
    outBytes.clear();
    if (hexMode)
    {
        bool ok = false;
        outBytes = parseHexString(text, &ok, &errOut);
        if (!ok)
        {
            return false;
        }
    }
    else
    {
        outBytes = text.toUtf8();
        if (ending == SerialLineEnding::Lf)
        {
            outBytes.append('\n');
        }
        else if (ending == SerialLineEnding::CrLf)
        {
            outBytes.append("\r\n");
        }
        else if (ending == SerialLineEnding::Cr)
        {
            outBytes.append('\r');
        }
    }

    if (outBytes.isEmpty())
    {
        return false;
    }
    outBytes = appendSerialChecksum(outBytes, checksum);
    return true;
}

bool SerialPanel::transmitSerialPayload(const QByteArray &payload, bool hexDisplay)
{
    if (!m_portOpen)
    {
        setStatusMessage(tr("Open a serial port before sending data"), true);
        return false;
    }
    if (payload.isEmpty())
    {
        return false;
    }
    m_controller->sendData(payload);
    m_logBuffer->appendTxBytes(payload, hexDisplay, QDateTime::currentMSecsSinceEpoch());
    if (m_viewStack->currentIndex() == 0)
    {
        m_printfView->notifyBufferUpdated();
        updateFilterStatsLabel();
    }
    return true;
}

bool SerialPanel::sendManualInputOnce()
{
    if (!m_portOpen)
    {
        setStatusMessage(tr("Open a serial port before sending data"), true);
        return false;
    }

    const QString text = m_sendEdit->text();
    const bool hex = m_hexSendCheck->isChecked();
    const auto ending = static_cast<SerialLineEnding>(m_lineEndingCombo->currentData().toInt());
    const auto checksum =
        static_cast<SerialChecksumMode>(m_checksumCombo->currentData().toInt());
    QByteArray payload;
    QString err;
    if (!buildPayloadBytes(text, hex, ending, checksum, payload, err))
    {
        if (!err.isEmpty())
        {
            setStatusMessage(tr("Invalid HEX input: %1").arg(err), true);
        }
        return false;
    }

    if (!transmitSerialPayload(payload, hex || checksum != SerialChecksumMode::None))
    {
        return false;
    }
    if (!m_repeatTimer->isActive() && !text.isEmpty())
    {
        recordTxHistory(text);
    }
    return true;
}

void SerialPanel::loadQuickCommands()
{
    m_quickCommands.clear();
    QSettings s(QStringLiteral("SecondHandCoder"), QStringLiteral("CherryLinkDesktop"));
    const QByteArray raw = s.value(QStringLiteral("Serial/QuickCommands")).toByteArray();
    if (raw.isEmpty())
    {
        m_quickCommands = {
            {QStringLiteral("AT Test"), QStringLiteral("AT"), false, SerialLineEnding::CrLf,
             SerialChecksumMode::None},
            {QStringLiteral("Modbus Read 0x0000"), QStringLiteral("01 03 00 00 00 01"), true,
             SerialLineEnding::None, SerialChecksumMode::Crc16ModbusLe},
            {QStringLiteral("Help / ?"), QStringLiteral("help"), false, SerialLineEnding::Lf,
             SerialChecksumMode::None},
        };
        return;
    }
    const QJsonArray arr = QJsonDocument::fromJson(raw).array();
    for (const QJsonValue &v : arr)
    {
        const QJsonObject o = v.toObject();
        QuickCommandItem item;
        item.name = o.value(QStringLiteral("name")).toString();
        item.payload = o.value(QStringLiteral("payload")).toString();
        item.hexMode = o.value(QStringLiteral("hexMode")).toBool(false);
        item.lineEnding =
            static_cast<SerialLineEnding>(o.value(QStringLiteral("lineEnding")).toInt(2));
        item.checksum =
            static_cast<SerialChecksumMode>(o.value(QStringLiteral("checksum")).toInt(0));
        if (!item.name.isEmpty())
        {
            m_quickCommands.push_back(item);
        }
    }
}

void SerialPanel::saveQuickCommands() const
{
    QJsonArray arr;
    for (const QuickCommandItem &it : m_quickCommands)
    {
        QJsonObject o;
        o[QStringLiteral("name")] = it.name;
        o[QStringLiteral("payload")] = it.payload;
        o[QStringLiteral("hexMode")] = it.hexMode;
        o[QStringLiteral("lineEnding")] = static_cast<int>(it.lineEnding);
        o[QStringLiteral("checksum")] = static_cast<int>(it.checksum);
        arr.append(o);
    }
    QSettings s(QStringLiteral("SecondHandCoder"), QStringLiteral("CherryLinkDesktop"));
    s.setValue(QStringLiteral("Serial/QuickCommands"),
               QJsonDocument(arr).toJson(QJsonDocument::Compact));
}

void SerialPanel::refreshQuickCommandsTable(int selectRow)
{
    m_quickTable->setRowCount(m_quickCommands.size());
    for (int i = 0; i < m_quickCommands.size(); ++i)
    {
        const QuickCommandItem &it = m_quickCommands.at(i);
        m_quickTable->setItem(i, 0, new QTableWidgetItem(it.name));
        QString desc = it.payload;
        if (it.hexMode)
        {
            desc.prepend(QStringLiteral("[HEX] "));
        }
        m_quickTable->setItem(i, 1, new QTableWidgetItem(desc));

        auto *btn = new QPushButton(tr("Send"), m_quickTable);
        btn->setMaximumWidth(54);
        connect(btn, &QPushButton::clicked, this, [this, i]() { sendQuickCommandAt(i); });
        m_quickTable->setCellWidget(i, 2, btn);
    }
    if (selectRow >= 0 && selectRow < m_quickTable->rowCount())
    {
        m_quickTable->selectRow(selectRow);
    }
}

void SerialPanel::sendQuickCommandAt(int row)
{
    if (row < 0 || row >= m_quickCommands.size())
    {
        return;
    }
    const QuickCommandItem &it = m_quickCommands.at(row);
    QByteArray payload;
    QString err;
    if (!buildPayloadBytes(it.payload, it.hexMode, it.lineEnding, it.checksum, payload, err))
    {
        setStatusMessage(err.isEmpty() ? tr("Quick command payload is empty.") : err, true);
        return;
    }
    (void)transmitSerialPayload(payload,
                                it.hexMode || it.checksum != SerialChecksumMode::None);
}

void SerialPanel::sendManualInput()
{
    if (m_repeatTimer->isActive())
    {
        stopRepeatSending();
        return;
    }

    if (!sendManualInputOnce())
    {
        return;
    }

    if (m_repeatCheck->isChecked())
    {
        m_repeatTimer->start(m_repeatSpin->value());
        updateButtonStyle(m_sendBtn, QStringLiteral("danger"));
        m_sendBtn->setText(tr("Stop Send"));
        setStatusMessage(tr("Timed send running (%1 ms)").arg(m_repeatSpin->value()));
    }
}

void SerialPanel::recordTxHistory(const QString &entry)
{
    if (!m_txHistory.isEmpty() && m_txHistory.last() == entry)
    {
        m_txHistoryPos = -1;
        return;
    }
    m_txHistory.push_back(entry);
    if (m_txHistory.size() > 50)
    {
        m_txHistory.removeFirst();
    }
    m_txHistoryPos = -1;
    updateHistoryButtonState();
}

void SerialPanel::clearCurrentView()
{
    m_pausedRxBuffer.clear();
    m_pausedDroppedBytes = 0;
    const int idx = m_viewStack->currentIndex();
    if (idx == 1)
    {
        m_vt100View->clearScreen();
    }
    else if (idx == 2)
    {
        m_waveformView->clearData();
    }
    else
    {
        m_logBuffer->clear();
        m_printfView->resetView();
        updateFilterStatsLabel();
    }
}

void SerialPanel::saveLogToFile()
{
    if (m_viewStack->currentIndex() == 2)
    {
        onExportWaveformCsv();
        return;
    }
    if (m_logBuffer->totalLineCount() == 0)
    {
        setStatusMessage(tr("No log data to save"), true);
        return;
    }

    const QString initDir = AppConfig::instance().lastDir(QStringLiteral("serial"));
    const QString defaultName =
        QStringLiteral("cherrylink_serial_%1.log")
            .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmmss")));
    const QString defPath = initDir.isEmpty() ? defaultName : QDir(initDir).filePath(defaultName);
    const QString path = QFileDialog::getSaveFileName(
        this,
        tr("Save Serial Log"),
        defPath,
        tr("Log Files (*.log *.txt);;All Files (*.*)"));
    if (path.isEmpty())
    {
        return;
    }
    AppConfig::instance().setLastDirFromFile(QStringLiteral("serial"), path);

    QString err;
    const bool filteredOnly = m_logBuffer->isFilterActive();
    if (m_logBuffer->saveToFile(path, m_timestampCheck->isChecked(), filteredOnly, &err))
    {
        setStatusMessage(tr("Saved log to %1").arg(path));
    }
    else
    {
        setStatusMessage(tr("Failed to save log: %1").arg(err), true);
    }
}

void SerialPanel::updateFilterText(const QString &text)
{
    m_logBuffer->setFilter(text, false);
    m_printfView->resetView();
    updateFilterStatsLabel();
}

void SerialPanel::updateFilterStatsLabel()
{
    const int total = m_logBuffer->totalLineCount();
    const int shown = m_logBuffer->visibleLineCount();
    if (m_logBuffer->isFilterActive())
    {
        m_filterCountLabel->setText(tr("%1 / %2 lines").arg(shown).arg(total));
    }
    else
    {
        m_filterCountLabel->setText(tr("%1 lines").arg(total));
    }
}

void SerialPanel::updateStatsText(quint64 rxTotal, quint64 txTotal, double rxBytesPerSec)
{
    m_lastRx = rxTotal;
    m_lastTx = txTotal;
    m_lastRate = rxBytesPerSec;
    m_statsLabel->setText(QStringLiteral("RX: %1  |  TX: %2  |  Rate: %3")
                              .arg(formatByteCount(rxTotal),
                                   formatByteCount(txTotal),
                                   formatRate(rxBytesPerSec)));
}

void SerialPanel::setStatusMessage(const QString &text, bool isError)
{
    m_statusLabel->setText(text);
    const ThemePalette &pal = ThemeManager::instance().palette();
    m_statusLabel->setStyleSheet(
        isError ? QStringLiteral("color: %1; font-weight: 600;").arg(pal.danger.name())
                : QString());
}

void SerialPanel::updateButtonStyle(QPushButton *btn, const QString &variant)
{
    btn->setProperty("variant", variant);
    if (QStyle *st = btn->style())
    {
        st->unpolish(btn);
        st->polish(btn);
    }
    btn->update();
}

QString SerialPanel::formatByteCount(quint64 bytes) const
{
    if (bytes < 1024ULL)
    {
        return QStringLiteral("%1 B").arg(bytes);
    }
    if (bytes < 1024ULL * 1024ULL)
    {
        return QStringLiteral("%1 KB").arg(static_cast<double>(bytes) / 1024.0, 0, 'f', 1);
    }
    return QStringLiteral("%1 MB").arg(static_cast<double>(bytes) / (1024.0 * 1024.0), 0, 'f', 2);
}

QString SerialPanel::formatRate(double bytesPerSec) const
{
    if (bytesPerSec < 1024.0)
    {
        return QStringLiteral("%1 B/s").arg(bytesPerSec, 0, 'f', 0);
    }
    if (bytesPerSec < 1024.0 * 1024.0)
    {
        return QStringLiteral("%1 KB/s").arg(bytesPerSec / 1024.0, 0, 'f', 1);
    }
    return QStringLiteral("%1 MB/s").arg(bytesPerSec / (1024.0 * 1024.0), 0, 'f', 2);
}

void SerialPanel::retranslateUi()
{
    m_titleLabel->setText(tr("Serial Console"));
    m_subtitleLabel->setText(
        tr("Dual-mode Printf log monitor & VT100/ANSI interactive shell (up to 4.5 Mbps)"));

    m_modeCombo->setItemText(0, tr("Display Mode"));
    m_modeCombo->setItemText(1, tr("VT100 Terminal"));
    m_modeCombo->setItemText(2, tr("Waveform Plotter"));
    m_quickCmdToggleBtn->setText(tr("Quick Cmds"));
    m_popoutBtn->setText(m_floating ? tr("Dock to Main Window") : tr("Pop Out Window"));

    m_portLabel->setText(tr("Port:"));
    m_refreshBtn->setText(tr("Refresh"));
    m_baudLabel->setText(tr("Baud:"));
    m_formatLabel->setText(tr("Format:"));
    m_autoReconnectCheck->setText(tr("Auto Reconnect"));
    m_openBtn->setText(m_portOpen ? tr("Close")
                                  : (m_waitingReconnect ? tr("Cancel Reconnect") : tr("Open")));
    m_fileXferBtn->setText(tr("Send File"));
    m_pauseRxBtn->setText(m_rxPaused ? tr("Resume RX") : tr("Pause RX"));
    m_clearBtn->setText(tr("Clear"));
    m_saveBtn->setText(tr("Save Log"));

    m_filterEdit->setPlaceholderText(tr("Filter logs (live match)..."));
    m_showTxCheck->setText(tr("Show TX"));
    m_timestampCheck->setText(tr("Timestamps"));
    m_autoScrollCheck->setText(tr("Auto-scroll"));
    m_localEchoCheck->setText(tr("Local Echo"));
    m_vtResetBtn->setText(tr("Reset VT100"));
    m_vtHintLabel->setText(tr("Interactive ANSI shell  |  Copy: Ctrl+Shift+C  Paste: Ctrl+Shift+V"));

    m_waveProtoLabel->setText(tr("Protocol:"));
    m_wavePointsLabel->setText(tr("Window:"));
    m_waveAutoYCheck->setText(tr("Auto Y"));
    m_waveCsvBtn->setText(tr("Export CSV"));

    m_quickTitleLabel->setText(tr("Quick Commands"));
    m_quickTable->setHorizontalHeaderLabels({tr("Name"), tr("Payload"), tr("Act")});
    m_quickNameEdit->setPlaceholderText(tr("Command name..."));
    m_quickDataEdit->setPlaceholderText(tr("Text or hex bytes..."));
    m_quickAddBtn->setText(tr("Add / Save"));
    m_quickDelBtn->setText(tr("Delete"));

    auto retranslateChecksumCombo = [this](QComboBox *cb) {
        cb->setItemText(0, tr("No CRC"));
        cb->setItemText(1, tr("CRC16-Modbus LE"));
        cb->setItemText(2, tr("CRC16-Modbus BE"));
        cb->setItemText(3, tr("Sum8"));
        cb->setItemText(4, tr("XOR8"));
    };
    retranslateChecksumCombo(m_checksumCombo);
    retranslateChecksumCombo(m_quickChecksumCombo);

    m_sendEdit->setPlaceholderText(tr("Enter text or hex bytes to send (Up/Down for history)..."));
    m_clearHistoryBtn->setText(tr("Clear History"));
    m_hexSendCheck->setText(tr("HEX Send"));
    m_repeatCheck->setText(tr("Repeat"));
    m_sendBtn->setText(m_repeatTimer->isActive() ? tr("Stop Send") : tr("Send"));
    m_resetStatsBtn->setText(tr("Reset Counters"));

    refreshQuickCommandsTable(m_quickTable->currentRow());
    updateHistoryButtonState();
    updateFilterStatsLabel();
    updateStatsText(m_lastRx, m_lastTx, m_lastRate);
}

void SerialPanel::refreshIcons()
{
    const ThemePalette &pal = ThemeManager::instance().palette();
    m_popoutBtn->setIcon(SvgIconHelper::tintedIcon(
        m_floating ? QStringLiteral(":/icons/dock-in.svg") : QStringLiteral(":/icons/popout.svg"),
        pal.textPrimary,
        QSize(16, 16)));
}

} // namespace CherryLink
