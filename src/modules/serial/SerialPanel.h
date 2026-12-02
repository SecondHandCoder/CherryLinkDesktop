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
class QStackedWidget;
class QTimer;

namespace CherryLink
{
class PrintfLogView;
class SerialController;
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

private:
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
    bool sendManualInputOnce();
    void stopRepeatSending();

    bool m_floating = false;
    bool m_portOpen = false;
    bool m_rxPaused = false;
    quint64 m_lastRx = 0;
    quint64 m_lastTx = 0;
    double m_lastRate = 0.0;
    QByteArray m_pausedRxBuffer;
    quint64 m_pausedDroppedBytes = 0;

    std::unique_ptr<SerialLogBuffer> m_logBuffer;
    SerialController *m_controller = nullptr;
    QTimer *m_repeatTimer = nullptr;

    QStringList m_txHistory;
    int m_txHistoryPos = -1;

    // Header
    QLabel *m_titleLabel = nullptr;
    QLabel *m_subtitleLabel = nullptr;
    QComboBox *m_modeCombo = nullptr;
    QComboBox *m_encodingCombo = nullptr;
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
    QPushButton *m_openBtn = nullptr;
    QPushButton *m_pauseRxBtn = nullptr;
    QPushButton *m_clearBtn = nullptr;
    QPushButton *m_saveBtn = nullptr;

    // View card & toolbars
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

    QFrame *m_terminalFrame = nullptr;
    QStackedWidget *m_viewStack = nullptr;
    PrintfLogView *m_printfView = nullptr;
    Vt100TerminalWidget *m_vt100View = nullptr;

    // Transmit card
    QFrame *m_sendCard = nullptr;
    QLineEdit *m_sendEdit = nullptr;
    QPushButton *m_clearHistoryBtn = nullptr;
    QCheckBox *m_hexSendCheck = nullptr;
    QComboBox *m_lineEndingCombo = nullptr;
    QCheckBox *m_repeatCheck = nullptr;
    QSpinBox *m_repeatSpin = nullptr;
    QPushButton *m_sendBtn = nullptr;

    // Bottom stats bar
    QLabel *m_statusLabel = nullptr;
    QLabel *m_statsLabel = nullptr;
    QPushButton *m_resetStatsBtn = nullptr;
};

} // namespace CherryLink
