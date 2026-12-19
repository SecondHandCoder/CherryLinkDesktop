#include "modules/serial/SerialFileTransferDialog.h"

#include "app/ThemeManager.h"
#include "core/AppConfig.h"
#include "modules/serial/SerialController.h"
#include "modules/serial/SerialProtocolHelpers.h"

#include <QComboBox>
#include <QCoreApplication>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>

namespace CherryLink
{
namespace
{
constexpr int kMaxRetries = 10;
constexpr int kInitMaxWaitSec = 30;
constexpr uint8_t kSoh = 0x01U;
constexpr uint8_t kEot = 0x04U;
constexpr uint8_t kAck = 0x06U;
constexpr uint8_t kNak = 0x15U;
constexpr uint8_t kCan = 0x18U;
constexpr uint8_t kCrcReq = 0x43U; // 'C'

QString trSerial(const char *src)
{
    return QCoreApplication::translate("CherryLink::SerialPanel", src);
}
} // namespace

SerialFileTransferDialog::SerialFileTransferDialog(SerialController *controller, QWidget *parent)
    : QDialog(parent)
    , m_controller(controller)
    , m_timeoutTimer(new QTimer(this))
{
    setWindowTitle(trSerial("Serial File Transfer (XMODEM / YMODEM)"));
    resize(540, 290);

    auto *root = new QVBoxLayout(this);
    root->setSpacing(10);

    auto *fileRow = new QHBoxLayout();
    fileRow->addWidget(new QLabel(trSerial("File:"), this));
    m_fileEdit = new QLineEdit(this);
    m_fileEdit->setPlaceholderText(trSerial("Select firmware or data file to send..."));
    m_browseBtn = new QPushButton(trSerial("Browse..."), this);
    fileRow->addWidget(m_fileEdit, 1);
    fileRow->addWidget(m_browseBtn);
    root->addLayout(fileRow);

    auto *protoRow = new QHBoxLayout();
    protoRow->addWidget(new QLabel(trSerial("Protocol:"), this));
    m_protoCombo = new QComboBox(this);
    m_protoCombo->addItem(QStringLiteral("YMODEM (1K + Header)"),
                          static_cast<int>(ProtoMode::Ymodem1K));
    m_protoCombo->addItem(QStringLiteral("XMODEM-CRC (128 B)"),
                          static_cast<int>(ProtoMode::XmodemCrc));
    m_protoCombo->addItem(QStringLiteral("XMODEM-1K (1024 B)"),
                          static_cast<int>(ProtoMode::Xmodem1K));
    m_protoCombo->addItem(QStringLiteral("XMODEM-Checksum (128 B)"),
                          static_cast<int>(ProtoMode::XmodemSum));
    protoRow->addWidget(m_protoCombo, 1);
    root->addLayout(protoRow);

    m_progressBar = new QProgressBar(this);
    m_progressBar->setRange(0, 100);
    m_progressBar->setValue(0);
    root->addWidget(m_progressBar);

    m_statsLabel = new QLabel(trSerial("Block: 0 / 0   |   Retries: 0"), this);
    m_statsLabel->setObjectName(QStringLiteral("MutedLabel"));
    root->addWidget(m_statsLabel);

    m_statusLabel = new QLabel(
        trSerial("Put target receiver in XMODEM/YMODEM receive mode, then click Start."), this);
    m_statusLabel->setWordWrap(true);
    root->addWidget(m_statusLabel);

    auto *btnRow = new QHBoxLayout();
    m_startBtn = new QPushButton(trSerial("Start Transfer"), this);
    m_startBtn->setProperty("variant", QStringLiteral("primary"));
    m_cancelBtn = new QPushButton(trSerial("Cancel"), this);
    m_cancelBtn->setProperty("variant", QStringLiteral("danger"));
    m_cancelBtn->setEnabled(false);
    m_closeBtn = new QPushButton(trSerial("Close"), this);
    btnRow->addWidget(m_startBtn);
    btnRow->addWidget(m_cancelBtn);
    btnRow->addStretch(1);
    btnRow->addWidget(m_closeBtn);
    root->addLayout(btnRow);

    m_timeoutTimer->setSingleShot(true);
    connect(m_timeoutTimer, &QTimer::timeout, this, &SerialFileTransferDialog::onTimeout);

    connect(m_browseBtn, &QPushButton::clicked, this, [this]() {
        const QString path = QFileDialog::getOpenFileName(
            this, trSerial("Select File to Send"),
            AppConfig::instance().lastDir(QStringLiteral("serial")),
            trSerial("Binary & Firmware Files (*.bin *.hex *.s19 *.img *.txt);;All Files (*.*)"));
        if (!path.isEmpty())
        {
            AppConfig::instance().setLastDirFromFile(QStringLiteral("serial"), path);
            m_fileEdit->setText(path);
        }
    });

    connect(m_startBtn, &QPushButton::clicked, this, &SerialFileTransferDialog::startTransfer);
    connect(m_cancelBtn, &QPushButton::clicked, this, [this]() { cancelTransfer(true); });
    connect(m_closeBtn, &QPushButton::clicked, this, &QDialog::accept);
}

SerialFileTransferDialog::~SerialFileTransferDialog()
{
    if (m_state != State::Idle)
    {
        cancelTransfer(true);
    }
}

void SerialFileTransferDialog::done(int result)
{
    if (m_state != State::Idle)
    {
        cancelTransfer(true);
    }
    QDialog::done(result);
}

SerialFileTransferDialog::ProtoMode SerialFileTransferDialog::currentProto() const
{
    return static_cast<ProtoMode>(m_protoCombo->currentData().toInt());
}

void SerialFileTransferDialog::startTransfer()
{
    if (!m_controller || !m_controller->isOpen())
    {
        QMessageBox::warning(this, trSerial("Port Closed"),
                             trSerial("Open a serial port before starting file transfer."));
        return;
    }

    const QString path = m_fileEdit->text().trimmed();
    QFile f(path);
    if (path.isEmpty() || !f.open(QIODevice::ReadOnly))
    {
        QMessageBox::warning(this, trSerial("File Error"),
                             trSerial("Cannot open selected file."));
        return;
    }
    m_fileData = f.readAll();
    if (m_fileData.isEmpty())
    {
        QMessageBox::warning(this, trSerial("File Error"),
                             trSerial("Selected file is empty."));
        return;
    }
    m_fileName = QFileInfo(path).fileName();

    const ProtoMode mode = currentProto();
    m_isYmodem = (mode == ProtoMode::Ymodem1K);
    m_use1K = (mode == ProtoMode::Ymodem1K || mode == ProtoMode::Xmodem1K);
    m_useCrc = (mode != ProtoMode::XmodemSum);
    m_blockSize = m_use1K ? 1024 : 128;
    m_totalBlocks = (m_fileData.size() + m_blockSize - 1) / m_blockSize;
    m_currentBlock = 0;
    m_retries = 0;
    m_totalRetries = 0;
    m_initElapsedSec = 0;
    m_consecutiveCan = 0;
    m_lastPacket.clear();

    m_fileEdit->setEnabled(false);
    m_browseBtn->setEnabled(false);
    m_protoCombo->setEnabled(false);
    m_startBtn->setEnabled(false);
    m_cancelBtn->setEnabled(true);
    m_progressBar->setValue(0);

    m_state = State::WaitInitHandshake;
    emit transferActiveChanged(true);

    if (m_rxConn)
    {
        disconnect(m_rxConn);
    }
    m_rxConn = connect(m_controller, &SerialController::dataReceived, this,
                       &SerialFileTransferDialog::onDataReceived);

    const ThemePalette &pal = ThemeManager::instance().palette();
    m_statusLabel->setStyleSheet(QStringLiteral("color: %1;").arg(pal.textMuted.name()));
    m_statusLabel->setText(trSerial("Waiting for receiver handshake ('C' / NAK)..."));
    updateProgressUi();
    m_timeoutTimer->start(1000);
}

void SerialFileTransferDialog::cancelTransfer(bool sendCan)
{
    m_timeoutTimer->stop();
    if (m_rxConn)
    {
        disconnect(m_rxConn);
        m_rxConn = {};
    }
    if (sendCan && m_controller && m_controller->isOpen() && m_state != State::Idle)
    {
        const QByteArray canSeq(2, static_cast<char>(kCan));
        m_controller->sendData(canSeq);
    }
    const bool wasActive = (m_state != State::Idle);
    m_state = State::Idle;
    m_fileEdit->setEnabled(true);
    m_browseBtn->setEnabled(true);
    m_protoCombo->setEnabled(true);
    m_startBtn->setEnabled(true);
    m_cancelBtn->setEnabled(false);
    if (wasActive)
    {
        emit transferActiveChanged(false);
        const ThemePalette &pal = ThemeManager::instance().palette();
        m_statusLabel->setStyleSheet(QStringLiteral("color: %1;").arg(pal.warning.name()));
        m_statusLabel->setText(trSerial("Transfer cancelled."));
    }
}

void SerialFileTransferDialog::finishTransfer(bool success, const QString &message)
{
    m_timeoutTimer->stop();
    if (m_rxConn)
    {
        disconnect(m_rxConn);
        m_rxConn = {};
    }
    m_state = State::Idle;
    m_fileEdit->setEnabled(true);
    m_browseBtn->setEnabled(true);
    m_protoCombo->setEnabled(true);
    m_startBtn->setEnabled(true);
    m_cancelBtn->setEnabled(false);
    emit transferActiveChanged(false);

    const ThemePalette &pal = ThemeManager::instance().palette();
    m_statusLabel->setStyleSheet(QStringLiteral("color: %1; font-weight: 600;")
                                     .arg(success ? pal.success.name() : pal.danger.name()));
    m_statusLabel->setText(message);
    if (success)
    {
        m_progressBar->setValue(100);
    }
}

void SerialFileTransferDialog::sendCurrentPacket()
{
    if (!m_controller || !m_controller->isOpen())
    {
        finishTransfer(false, trSerial("Serial port closed during transfer."));
        return;
    }

    if (m_state == State::WaitYmodemHeaderAck)
    {
        m_lastPacket =
            buildYmodemHeaderPacket(m_fileName, static_cast<quint64>(m_fileData.size()));
    }
    else if (m_state == State::WaitYmodemEndAck)
    {
        m_lastPacket = buildYmodemHeaderPacket(QString(), 0ULL);
    }
    else if (m_state == State::SendingData)
    {
        const int off = (m_currentBlock - 1) * m_blockSize;
        const QByteArray slice = m_fileData.mid(off, m_blockSize);
        const uint8_t seq = static_cast<uint8_t>(m_currentBlock & 0xFF);
        m_lastPacket = buildXmodemPacket(seq, slice, m_use1K, m_useCrc);
    }
    else
    {
        return;
    }

    m_controller->sendData(m_lastPacket);
    updateProgressUi();
    m_timeoutTimer->start(3000);
}

void SerialFileTransferDialog::updateProgressUi()
{
    const int pct = (m_totalBlocks > 0)
                        ? qBound(0, (m_currentBlock * 100) / m_totalBlocks, 100)
                        : 0;
    m_progressBar->setValue(pct);
    m_statsLabel->setText(trSerial("Block: %1 / %2   |   Retries: %3")
                              .arg(m_currentBlock)
                              .arg(m_totalBlocks)
                              .arg(m_totalRetries));
}

void SerialFileTransferDialog::onDataReceived(const QByteArray &chunk)
{
    if (m_state == State::Idle)
    {
        return;
    }

    for (unsigned char b : chunk)
    {
        if (b == kCan)
        {
            ++m_consecutiveCan;
            if (m_consecutiveCan >= 2)
            {
                finishTransfer(false, trSerial("Transfer aborted by remote receiver (CAN)."));
                return;
            }
            continue;
        }
        m_consecutiveCan = 0;

        switch (m_state)
        {
        case State::WaitInitHandshake:
        {
            if (m_isYmodem && b == kCrcReq)
            {
                m_retries = 0;
                m_state = State::WaitYmodemHeaderAck;
                m_statusLabel->setText(trSerial("Sending YMODEM header (%1)...").arg(m_fileName));
                sendCurrentPacket();
            }
            else if (!m_isYmodem && ((m_useCrc && b == kCrcReq) || (!m_useCrc && b == kNak)))
            {
                m_retries = 0;
                m_currentBlock = 1;
                m_state = State::SendingData;
                m_statusLabel->setText(trSerial("Sending blocks..."));
                sendCurrentPacket();
            }
            break;
        }

        case State::WaitYmodemHeaderAck:
        {
            if (b == kAck)
            {
                m_retries = 0;
                m_state = State::WaitYmodemDataC;
                m_timeoutTimer->start(3000);
            }
            else if (b == kNak || b == kCrcReq)
            {
                if (++m_retries > kMaxRetries)
                {
                    finishTransfer(false, trSerial("Receiver rejected YMODEM header after max retries."));
                    return;
                }
                ++m_totalRetries;
                sendCurrentPacket();
            }
            break;
        }

        case State::WaitYmodemDataC:
        {
            if (b == kCrcReq)
            {
                m_retries = 0;
                m_currentBlock = 1;
                m_state = State::SendingData;
                m_statusLabel->setText(trSerial("Sending blocks..."));
                sendCurrentPacket();
            }
            break;
        }

        case State::SendingData:
        {
            if (b == kAck)
            {
                m_retries = 0;
                if (m_currentBlock < m_totalBlocks)
                {
                    ++m_currentBlock;
                    sendCurrentPacket();
                }
                else
                {
                    m_state = State::WaitEotAck1;
                    m_statusLabel->setText(trSerial("Sending EOT..."));
                    m_controller->sendData(QByteArray(1, static_cast<char>(kEot)));
                    m_timeoutTimer->start(3000);
                }
            }
            else if (b == kNak || (m_currentBlock == 1 && b == kCrcReq))
            {
                if (++m_retries > kMaxRetries)
                {
                    finishTransfer(false, trSerial("Max retries exceeded on block %1.").arg(m_currentBlock));
                    return;
                }
                ++m_totalRetries;
                sendCurrentPacket();
            }
            break;
        }

        case State::WaitEotAck1:
        {
            if (b == kAck)
            {
                if (m_isYmodem)
                {
                    m_retries = 0;
                    m_state = State::WaitYmodemEndC;
                    m_timeoutTimer->start(2000);
                }
                else
                {
                    finishTransfer(true, trSerial("Sent %1 (%2 bytes) successfully.")
                                             .arg(m_fileName)
                                             .arg(m_fileData.size()));
                    return;
                }
            }
            else if (b == kNak)
            {
                m_state = State::WaitEotAck2;
                m_controller->sendData(QByteArray(1, static_cast<char>(kEot)));
                m_timeoutTimer->start(3000);
            }
            break;
        }

        case State::WaitEotAck2:
        {
            if (b == kAck)
            {
                if (m_isYmodem)
                {
                    m_retries = 0;
                    m_state = State::WaitYmodemEndC;
                    m_timeoutTimer->start(2000);
                }
                else
                {
                    finishTransfer(true, trSerial("Sent %1 (%2 bytes) successfully.")
                                             .arg(m_fileName)
                                             .arg(m_fileData.size()));
                    return;
                }
            }
            else if (b == kNak)
            {
                if (++m_retries > kMaxRetries)
                {
                    finishTransfer(false, trSerial("Receiver did not ACK EOT."));
                    return;
                }
                ++m_totalRetries;
                m_controller->sendData(QByteArray(1, static_cast<char>(kEot)));
                m_timeoutTimer->start(3000);
            }
            break;
        }

        case State::WaitYmodemEndC:
        {
            if (b == kCrcReq)
            {
                m_retries = 0;
                m_state = State::WaitYmodemEndAck;
                sendCurrentPacket();
            }
            break;
        }

        case State::WaitYmodemEndAck:
        {
            if (b == kAck)
            {
                finishTransfer(true, trSerial("Sent %1 (%2 bytes) via YMODEM successfully.")
                                         .arg(m_fileName)
                                         .arg(m_fileData.size()));
                return;
            }
            break;
        }

        case State::Idle:
        default:
            break;
        }
    }

    Q_UNUSED(kSoh)
}

void SerialFileTransferDialog::onTimeout()
{
    if (m_state == State::Idle)
    {
        return;
    }

    if (m_state == State::WaitInitHandshake)
    {
        ++m_initElapsedSec;
        if (m_initElapsedSec >= kInitMaxWaitSec)
        {
            finishTransfer(false, trSerial("Timed out waiting for receiver handshake."));
            return;
        }
        m_statusLabel->setText(
            trSerial("Waiting for receiver handshake ('C' / NAK)... (%1/%2 s)")
                .arg(m_initElapsedSec)
                .arg(kInitMaxWaitSec));
        m_timeoutTimer->start(1000);
        return;
    }

    if (m_state == State::WaitYmodemEndC)
    {
        // Some YMODEM receivers skip final 'C' after ACK'ing EOT
        finishTransfer(true, trSerial("Sent %1 (%2 bytes) via YMODEM successfully.")
                                 .arg(m_fileName)
                                 .arg(m_fileData.size()));
        return;
    }

    if (++m_retries > kMaxRetries)
    {
        finishTransfer(false, trSerial("Transfer timed out after max retries."));
        return;
    }
    ++m_totalRetries;

    if (m_state == State::WaitEotAck1 || m_state == State::WaitEotAck2)
    {
        m_controller->sendData(QByteArray(1, static_cast<char>(kEot)));
        m_timeoutTimer->start(3000);
    }
    else if (!m_lastPacket.isEmpty())
    {
        m_controller->sendData(m_lastPacket);
        updateProgressUi();
        m_timeoutTimer->start(3000);
    }
}

} // namespace CherryLink
