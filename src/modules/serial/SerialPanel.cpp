#include "modules/serial/SerialPanel.h"

#include "app/ThemeManager.h"
#include "core/AppConfig.h"
#include "core/AppLog.h"
#include "core/DeviceManager.h"
#include "modules/serial/PrintfLogView.h"
#include "modules/serial/SerialController.h"
#include "modules/serial/Vt100TerminalWidget.h"
#include "widgets/SvgIconHelper.h"

#include <QAction>
#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QEvent>
#include <QFileDialog>
#include <QFrame>
#include <QHBoxLayout>
#include <QIntValidator>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPushButton>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStyle>
#include <QTimer>
#include <QVBoxLayout>

namespace CherryLink
{
namespace
{
constexpr int kMaxPausedBufferBytes = 4 * 1024 * 1024;
} // namespace

SerialPanel::SerialPanel(QWidget *parent)
    : QWidget(parent)
    , m_logBuffer(std::make_unique<SerialLogBuffer>(100000))
    , m_controller(new SerialController(this))
    , m_repeatTimer(new QTimer(this))
{
    setMinimumSize(640, 420);

    auto *rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(16, 14, 16, 12);
    rootLayout->setSpacing(10);

    // 1. Page header + mode/encoding + Pop-out / Dock-in button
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
    m_modeCombo->addItems({QString(), QString()});

    m_encodingCombo = new QComboBox(this);
    m_encodingCombo->addItems({QStringLiteral("UTF-8"),
                               QStringLiteral("GBK"),
                               QStringLiteral("ASCII"),
                               QStringLiteral("HEX")});

    m_popoutBtn = new QPushButton(this);
    m_popoutBtn->setIconSize(QSize(16, 16));

    headerRow->addLayout(titleCol, 1);
    headerRow->addWidget(m_modeCombo);
    headerRow->addWidget(m_encodingCombo);
    headerRow->addWidget(m_popoutBtn);
    rootLayout->addLayout(headerRow);

    // 2. Port & serial parameter card
    m_connCard = new QFrame(this);
    m_connCard->setObjectName(QStringLiteral("CardPanel"));
    auto *connLayout = new QHBoxLayout(m_connCard);
    connLayout->setContentsMargins(12, 8, 12, 8);
    connLayout->setSpacing(6);

    m_portLabel = new QLabel(m_connCard);
    m_portCombo = new QComboBox(m_connCard);
    m_portCombo->setMinimumWidth(148);
    m_portCombo->setSizeAdjustPolicy(QComboBox::AdjustToContentsOnFirstShow);
    m_refreshBtn = new QPushButton(m_connCard);

    m_baudLabel = new QLabel(m_connCard);
    m_baudCombo = new QComboBox(m_connCard);
    m_baudCombo->setEditable(true);
    m_baudCombo->setMinimumWidth(96);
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

    m_openBtn = new QPushButton(m_connCard);
    updateButtonStyle(m_openBtn, QStringLiteral("primary"));
    m_pauseRxBtn = new QPushButton(m_connCard);
    m_pauseRxBtn->setCheckable(true);
    m_clearBtn = new QPushButton(m_connCard);
    m_saveBtn = new QPushButton(m_connCard);

    connLayout->addWidget(m_portLabel);
    connLayout->addWidget(m_portCombo);
    connLayout->addWidget(m_refreshBtn);
    connLayout->addSpacing(2);
    connLayout->addWidget(m_baudLabel);
    connLayout->addWidget(m_baudCombo);
    connLayout->addSpacing(2);
    connLayout->addWidget(m_formatLabel);
    connLayout->addWidget(m_dataBitsCombo);
    connLayout->addWidget(m_parityCombo);
    connLayout->addWidget(m_stopBitsCombo);
    connLayout->addSpacing(4);
    connLayout->addWidget(m_dtrCheck);
    connLayout->addWidget(m_rtsCheck);
    connLayout->addStretch(1);
    connLayout->addWidget(m_openBtn);
    connLayout->addWidget(m_pauseRxBtn);
    connLayout->addWidget(m_clearBtn);
    connLayout->addWidget(m_saveBtn);
    rootLayout->addWidget(m_connCard);

    // 3. Main Log / VT100 Terminal card
    m_viewCard = new QFrame(this);
    m_viewCard->setObjectName(QStringLiteral("CardPanel"));
    auto *cardLayout = new QVBoxLayout(m_viewCard);
    cardLayout->setContentsMargins(10, 8, 10, 10);
    cardLayout->setSpacing(8);

    // Sub-toolbar stacked between Printf controls & VT100 controls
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

    m_toolbarStack->addWidget(printfToolbar);
    m_toolbarStack->addWidget(vtToolbar);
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
    m_viewStack->addWidget(m_printfView);
    m_viewStack->addWidget(m_vt100View);
    termLayout->addWidget(m_viewStack, 1);

    cardLayout->addWidget(m_terminalFrame, 1);
    rootLayout->addWidget(m_viewCard, 1);

    // 4. Transmit card (Display Mode)
    m_sendCard = new QFrame(this);
    m_sendCard->setObjectName(QStringLiteral("CardPanel"));
    auto *sendLayout = new QHBoxLayout(m_sendCard);
    sendLayout->setContentsMargins(12, 8, 12, 8);
    sendLayout->setSpacing(8);

    m_sendEdit = new QLineEdit(m_sendCard);
    m_sendEdit->setClearButtonEnabled(true);
    m_sendEdit->setContextMenuPolicy(Qt::CustomContextMenu);
    m_sendEdit->installEventFilter(this);
    m_clearHistoryBtn = new QPushButton(m_sendCard);
    m_clearHistoryBtn->setProperty("variant", QStringLiteral("ghost"));
    m_hexSendCheck = new QCheckBox(m_sendCard);
    m_lineEndingCombo = new QComboBox(m_sendCard);
    m_lineEndingCombo->addItem(QStringLiteral("None"), static_cast<int>(SerialLineEnding::None));
    m_lineEndingCombo->addItem(QStringLiteral("\\n"), static_cast<int>(SerialLineEnding::Lf));
    m_lineEndingCombo->addItem(QStringLiteral("\\r\\n"), static_cast<int>(SerialLineEnding::CrLf));
    m_lineEndingCombo->addItem(QStringLiteral("\\r"), static_cast<int>(SerialLineEnding::Cr));
    m_lineEndingCombo->setCurrentIndex(2); // \r\n default

    m_repeatCheck = new QCheckBox(m_sendCard);
    m_repeatSpin = new QSpinBox(m_sendCard);
    m_repeatSpin->setRange(10, 60000);
    m_repeatSpin->setSingleStep(100);
    m_repeatSpin->setValue(1000);
    m_repeatSpin->setSuffix(QStringLiteral(" ms"));
    m_repeatSpin->setFixedWidth(106);

    m_sendBtn = new QPushButton(m_sendCard);
    updateButtonStyle(m_sendBtn, QStringLiteral("primary"));

    sendLayout->addWidget(m_sendEdit, 1);
    sendLayout->addWidget(m_clearHistoryBtn);
    sendLayout->addWidget(m_hexSendCheck);
    sendLayout->addWidget(m_lineEndingCombo);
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
    m_modeCombo->setCurrentIndex(cfg.serialDisplayMode());
    m_encodingCombo->setCurrentIndex(cfg.serialEncoding());
    m_showTxCheck->setChecked(cfg.serialShowTx());
    m_logBuffer->setShowTx(cfg.serialShowTx());
    m_timestampCheck->setChecked(cfg.serialTimestamps());
    m_printfView->setShowTimestamp(cfg.serialTimestamps());
    m_logBuffer->setEncoding(static_cast<SerialEncoding>(cfg.serialEncoding()));

    // Signals wiring
    connect(m_popoutBtn, &QPushButton::clicked, this, &SerialPanel::popoutToggleRequested);
    connect(m_refreshBtn, &QPushButton::clicked, this, &SerialPanel::refreshPorts);
    connect(m_openBtn, &QPushButton::clicked, this, &SerialPanel::togglePortOpen);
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
    const QString activeUid = DeviceManager::instance().currentIdentity().serialNumber;
    const QVector<SerialPortDescriptor> ports = SerialController::enumeratePorts(activeUid);

    m_portCombo->clear();
    int selectedIdx = 0;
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
        }
        else if (!prevPort.isEmpty() && p.portName == prevPort)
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
        stopRepeatSending();
        m_repeatCheck->setChecked(false);
        m_controller->closePort();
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

    setStatusMessage(tr("Opening %1...").arg(portName));
    m_controller->openPort(settings);
}

void SerialPanel::onModeChanged(int index)
{
    const bool vtMode = (index == static_cast<int>(SerialDisplayMode::Vt100Mode));
    AppConfig::instance().setSerialDisplayMode(index);

    m_toolbarStack->setCurrentIndex(vtMode ? 1 : 0);
    m_viewStack->setCurrentIndex(vtMode ? 1 : 0);
    m_encodingCombo->setEnabled(!vtMode);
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

    if (m_viewStack->currentIndex() == 0)
    {
        m_printfView->notifyBufferUpdated();
        updateFilterStatsLabel();
    }
}

void SerialPanel::toggleRxPaused(bool paused)
{
    m_rxPaused = paused;
    updateButtonStyle(m_pauseRxBtn, paused ? QStringLiteral("warning") : QString());
    m_pauseRxBtn->setText(paused ? tr("Resume RX") : tr("Pause RX"));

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
    m_portCombo->setEnabled(!open);
    m_refreshBtn->setEnabled(!open);
    m_baudCombo->setEnabled(!open);
    m_dataBitsCombo->setEnabled(!open);
    m_parityCombo->setEnabled(!open);
    m_stopBitsCombo->setEnabled(!open);

    updateButtonStyle(m_openBtn, open ? QStringLiteral("danger") : QStringLiteral("primary"));
    m_openBtn->setText(open ? tr("Close") : tr("Open"));

    if (open)
    {
        setStatusMessage(tr("Connected to %1 (%2)").arg(portName, detail));
        AppLog::instance().info(QStringLiteral("Serial"),
                                QStringLiteral("Opened %1 @ %2").arg(portName, detail));
    }
    else
    {
        stopRepeatSending();
        m_repeatCheck->setChecked(false);
        if (detail.isEmpty())
        {
            setStatusMessage(tr("Port closed"));
        }
        AppLog::instance().info(QStringLiteral("Serial"), QStringLiteral("Serial port closed."));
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

bool SerialPanel::sendManualInputOnce()
{
    if (!m_portOpen)
    {
        setStatusMessage(tr("Open a serial port before sending data"), true);
        return false;
    }

    const QString text = m_sendEdit->text();
    QByteArray payload;
    if (m_hexSendCheck->isChecked())
    {
        bool ok = false;
        QString err;
        payload = parseHexString(text, &ok, &err);
        if (!ok)
        {
            setStatusMessage(tr("Invalid HEX input: %1").arg(err), true);
            return false;
        }
    }
    else
    {
        payload = text.toUtf8();
        const auto ending = static_cast<SerialLineEnding>(m_lineEndingCombo->currentData().toInt());
        if (ending == SerialLineEnding::Lf)
        {
            payload.append('\n');
        }
        else if (ending == SerialLineEnding::CrLf)
        {
            payload.append("\r\n");
        }
        else if (ending == SerialLineEnding::Cr)
        {
            payload.append('\r');
        }
    }

    if (payload.isEmpty())
    {
        return false;
    }

    m_controller->sendData(payload);
    m_logBuffer->appendTxBytes(payload, m_hexSendCheck->isChecked(),
                               QDateTime::currentMSecsSinceEpoch());
    if (m_viewStack->currentIndex() == 0)
    {
        m_printfView->notifyBufferUpdated();
        updateFilterStatsLabel();
    }
    if (!m_repeatTimer->isActive() && !text.isEmpty())
    {
        recordTxHistory(text);
    }
    return true;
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
    if (m_viewStack->currentIndex() == 1)
    {
        m_vt100View->clearScreen();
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
    if (m_logBuffer->totalLineCount() == 0)
    {
        setStatusMessage(tr("No log data to save"), true);
        return;
    }

    const QString defaultName =
        QStringLiteral("cherrylink_serial_%1.log")
            .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmmss")));
    const QString path = QFileDialog::getSaveFileName(
        this,
        tr("Save Serial Log"),
        defaultName,
        tr("Log Files (*.log *.txt);;All Files (*.*)"));
    if (path.isEmpty())
    {
        return;
    }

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
    m_popoutBtn->setText(m_floating ? tr("Dock to Main Window") : tr("Pop Out Window"));

    m_portLabel->setText(tr("Port:"));
    m_refreshBtn->setText(tr("Refresh"));
    m_baudLabel->setText(tr("Baud:"));
    m_formatLabel->setText(tr("Format:"));
    m_openBtn->setText(m_portOpen ? tr("Close") : tr("Open"));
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

    m_sendEdit->setPlaceholderText(tr("Enter text or hex bytes to send (Up/Down for history)..."));
    m_clearHistoryBtn->setText(tr("Clear History"));
    m_hexSendCheck->setText(tr("HEX Send"));
    m_repeatCheck->setText(tr("Repeat"));
    m_sendBtn->setText(m_repeatTimer->isActive() ? tr("Stop Send") : tr("Send"));
    m_resetStatsBtn->setText(tr("Reset Counters"));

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
