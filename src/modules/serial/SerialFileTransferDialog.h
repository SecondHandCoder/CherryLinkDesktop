#pragma once

#include <QByteArray>
#include <QDialog>
#include <QMetaObject>

class QComboBox;
class QLabel;
class QLineEdit;
class QProgressBar;
class QPushButton;
class QTimer;

namespace CherryLink
{
class SerialController;

/**
 * @brief 串口 XMODEM / YMODEM 固件/文件发送弹窗
 */
class SerialFileTransferDialog final : public QDialog
{
    Q_OBJECT

public:
    explicit SerialFileTransferDialog(SerialController *controller, QWidget *parent = nullptr);
    ~SerialFileTransferDialog() override;

    void done(int result) override;

signals:
    void transferActiveChanged(bool active);

private:
    enum class ProtoMode
    {
        Ymodem1K = 0,
        XmodemCrc = 1,
        Xmodem1K = 2,
        XmodemSum = 3
    };

    enum class State
    {
        Idle = 0,
        WaitInitHandshake,
        WaitYmodemHeaderAck,
        WaitYmodemDataC,
        SendingData,
        WaitEotAck1,
        WaitEotAck2,
        WaitYmodemEndC,
        WaitYmodemEndAck
    };

    void onDataReceived(const QByteArray &chunk);
    void onTimeout();
    void startTransfer();
    void cancelTransfer(bool sendCan = true);
    void finishTransfer(bool success, const QString &message);
    void sendCurrentPacket();
    void updateProgressUi();
    ProtoMode currentProto() const;

    SerialController *m_controller = nullptr;
    QMetaObject::Connection m_rxConn;
    QTimer *m_timeoutTimer = nullptr;

    QLineEdit *m_fileEdit = nullptr;
    QPushButton *m_browseBtn = nullptr;
    QComboBox *m_protoCombo = nullptr;
    QProgressBar *m_progressBar = nullptr;
    QLabel *m_statsLabel = nullptr;
    QLabel *m_statusLabel = nullptr;
    QPushButton *m_startBtn = nullptr;
    QPushButton *m_cancelBtn = nullptr;
    QPushButton *m_closeBtn = nullptr;

    State m_state = State::Idle;
    QByteArray m_fileData;
    QString m_fileName;
    int m_blockSize = 1024;
    bool m_use1K = true;
    bool m_useCrc = true;
    bool m_isYmodem = true;
    int m_totalBlocks = 0;
    int m_currentBlock = 0; // 1-based data block index; 0 = YMODEM header
    int m_retries = 0;
    int m_totalRetries = 0;
    int m_initElapsedSec = 0;
    int m_consecutiveCan = 0;
    QByteArray m_lastPacket;
};

} // namespace CherryLink
