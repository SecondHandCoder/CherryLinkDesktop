#pragma once

#include "modules/serial/SerialLogBuffer.h"
#include "modules/serial/SerialTypes.h"

#include <QStringList>
#include <QWidget>
#include <memory>

class QCheckBox;
class QComboBox;
class QFrame;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;
class QSplitter;
class QStackedWidget;
class QTableWidget;
class QTimer;

namespace CherryLink
{
class PrintfLogView;
class SerialController;
class SerialWaveformWidget;
class Vt100TerminalWidget;

/**
 * @brief 模块 2：双模式串口工具（支持主窗口独立大页与独立浮窗无缝切换，共用同一后台与缓冲区）
 */
class SerialPanel final : public QWidget
{
    Q_OBJECT

public:
    explicit SerialPanel(QWidget *parent = nullptr);
    ~SerialPanel() override;

    void setFloating(bool floating);

signals:
    void popoutToggleRequested();

protected:
    void changeEvent(QEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private slots:
    void refreshPorts();
    void togglePortOpen();
    void onModeChanged(int index);
    void onEncodingChanged(int index);
    void onDataReceived(const QByteArray &chunk);
    void onConnectionChanged(bool open, const QString &portName, const QString &detail);
    void onSerialError(const QString &message);
    void onStatsUpdated(quint64 rxTotal, quint64 txTotal, double rxBytesPerSec);
    void sendManualInput();
    void clearCurrentView();
    void saveLogToFile();
    void updateFilterText(const QString &text);
    void toggleRxPaused(bool paused);
    void clearTxHistory();
    void openFileTransferDialog();
    void onReconnectTimerTick();
    void onExportWaveformCsv();

private:
    struct QuickCommandItem
    {
        QString name;
        QString payload;
        bool hexMode = false;
        SerialLineEnding lineEnding = SerialLineEnding::CrLf;
        SerialChecksumMode checksum = SerialChecksumMode::None;
    };

    void retranslateUi();
    void refreshIcons();
    void updateButtonStyle(QPushButton *btn, const QString &variant);
    void updateHistoryButtonState();
    void updateFilterStatsLabel();
    void updateStatsText(quint64 rxTotal, quint64 txTotal, double rxBytesPerSec);
    void setStatusMessage(const QString &text, bool isError = false);
    void recordTxHistory(const QString &entry);
    QString formatByteCount(quint64 bytes) const;
    QString formatRate(double bytesPerSec) const;
    bool buildPayloadBytes(const QString &text, bool hexMode, SerialLineEnding ending,
                           SerialChecksumMode checksum, QByteArray &outBytes, QString &errOut) const;
    bool transmitSerialPayload(const QByteArray &payload, bool hexDisplay);
    bool sendManualInputOnce();
    void stopRepeatSending();
    void cancelPendingReconnect();
    void loadQuickCommands();
    void saveQuickCommands() const;
    void refreshQuickCommandsTable(int selectRow = -1);
    void sendQuickCommandAt(int row);

    bool m_floating = false;
    bool m_portOpen = false;
    bool m_rxPaused = false;
    bool m_fileTransferActive = false;
    bool m_userRequestedClose = false;
    bool m_wasConnectedOnce = false;
    bool m_waitingReconnect = false;
    SerialSettings m_lastOpenSettings;
    quint64 m_lastRx = 0;
    quint64 m_lastTx = 0;
    double m_lastRate = 0.0;
    QByteArray m_pausedRxBuffer;
    quint64 m_pausedDroppedBytes = 0;

    std::unique_ptr<SerialLogBuffer> m_logBuffer;
    SerialController *m_controller = nullptr;
    QTimer *m_repeatTimer = nullptr;
    QTimer *m_reconnectTimer = nullptr;

    QStringList m_txHistory;
    int m_txHistoryPos = -1;
    QVector<QuickCommandItem> m_quickCommands;

    // Header
    QLabel *m_titleLabel = nullptr;
    QLabel *m_subtitleLabel = nullptr;
    QComboBox *m_modeCombo = nullptr;
    QComboBox *m_encodingCombo = nullptr;
    QPushButton *m_quickCmdToggleBtn = nullptr;
    QPushButton *m_popoutBtn = nullptr;

    // Connection card
    QFrame *m_connCard = nullptr;
    QLabel *m_portLabel = nullptr;
    QComboBox *m_portCombo = nullptr;
    QPushButton *m_refreshBtn = nullptr;
    QLabel *m_baudLabel = nullptr;
    QComboBox *m_baudCombo = nullptr;
    QLabel *m_formatLabel = nullptr;
    QComboBox *m_dataBitsCombo = nullptr;
    QComboBox *m_parityCombo = nullptr;
    QComboBox *m_stopBitsCombo = nullptr;
    QCheckBox *m_dtrCheck = nullptr;
    QCheckBox *m_rtsCheck = nullptr;
    QCheckBox *m_autoReconnectCheck = nullptr;
    QPushButton *m_openBtn = nullptr;
    QPushButton *m_fileXferBtn = nullptr;
    QPushButton *m_pauseRxBtn = nullptr;
    QPushButton *m_clearBtn = nullptr;
    QPushButton *m_saveBtn = nullptr;

    // View card & toolbars + Quick Commands splitter
    QSplitter *m_mainSplitter = nullptr;
    QFrame *m_viewCard = nullptr;
    QStackedWidget *m_toolbarStack = nullptr;
    QLineEdit *m_filterEdit = nullptr;
    QLabel *m_filterCountLabel = nullptr;
    QCheckBox *m_showTxCheck = nullptr;
    QCheckBox *m_timestampCheck = nullptr;
    QCheckBox *m_autoScrollCheck = nullptr;

    QCheckBox *m_localEchoCheck = nullptr;
    QPushButton *m_vtResetBtn = nullptr;
    QLabel *m_vtHintLabel = nullptr;

    QLabel *m_waveProtoLabel = nullptr;
    QComboBox *m_waveProtoCombo = nullptr;
    QLabel *m_wavePointsLabel = nullptr;
    QSpinBox *m_wavePointsSpin = nullptr;
    QCheckBox *m_waveAutoYCheck = nullptr;
    QPushButton *m_waveCsvBtn = nullptr;

    QFrame *m_terminalFrame = nullptr;
    QStackedWidget *m_viewStack = nullptr;
    PrintfLogView *m_printfView = nullptr;
    Vt100TerminalWidget *m_vt100View = nullptr;
    SerialWaveformWidget *m_waveformView = nullptr;

    // Quick Commands side panel
    QFrame *m_quickCmdPanel = nullptr;
    QLabel *m_quickTitleLabel = nullptr;
    QTableWidget *m_quickTable = nullptr;
    QLineEdit *m_quickNameEdit = nullptr;
    QLineEdit *m_quickDataEdit = nullptr;
    QCheckBox *m_quickHexCheck = nullptr;
    QComboBox *m_quickEndingCombo = nullptr;
    QComboBox *m_quickChecksumCombo = nullptr;
    QPushButton *m_quickAddBtn = nullptr;
    QPushButton *m_quickDelBtn = nullptr;
    QPushButton *m_quickUpBtn = nullptr;
    QPushButton *m_quickDownBtn = nullptr;

    // Transmit card
    QFrame *m_sendCard = nullptr;
    QLineEdit *m_sendEdit = nullptr;
    QPushButton *m_clearHistoryBtn = nullptr;
    QCheckBox *m_hexSendCheck = nullptr;
    QComboBox *m_lineEndingCombo = nullptr;
    QComboBox *m_checksumCombo = nullptr;
    QCheckBox *m_repeatCheck = nullptr;
    QSpinBox *m_repeatSpin = nullptr;
    QPushButton *m_sendBtn = nullptr;

    // Bottom stats bar
    QLabel *m_statusLabel = nullptr;
    QLabel *m_statsLabel = nullptr;
    QPushButton *m_resetStatsBtn = nullptr;
};

} // namespace CherryLink
