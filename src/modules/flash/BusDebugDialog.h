#pragma once

#include "core/HardwareTypes.h"

#include <QByteArray>
#include <QDialog>
#include <QVector>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QSpinBox;
class QWidget;

namespace CherryLink
{

/**
 * @brief 通用 SPI / I2C 自由收发调试台（复用固件 SPI_XFER 0x10 / I2C_XFER 0x20 / SET_PIN 0x03）
 */
class BusDebugDialog final : public QDialog
{
    Q_OBJECT

public:
    BusDebugDialog(PinoutMode initialBus, quint32 initialClkHz, QWidget *parent = nullptr);
    ~BusDebugDialog() override;

    void done(int result) override;

private:
    struct PresetItem
    {
        QString name;
        bool isI2c = false;
        quint8 i2cAddr = 0x50U;
        QString txHex;
        int rxLen = 0;
        bool keepCs = false;
    };

    void rebuildClockList(PinoutMode mode, quint32 preferredHz = 0U);
    void updateBusControlsVisibility();
    void loadPresets();
    void saveUserPresets() const;
    void refreshPresetCombo(const QString &selectName = QString());
    void setBusy(bool busy);
    void appendLogLine(const QString &line);
    bool parseTxHex(QByteArray &outBytes, QString &errOut) const;
    bool parseI2cAddr(uint8_t &addrOut) const;
    quint32 currentClockHz() const;
    PinoutMode currentBusMode() const;

    QComboBox *m_busCombo = nullptr;
    QComboBox *m_clockCombo = nullptr;
    QPushButton *m_releaseBtn = nullptr;

    QWidget *m_spiBar = nullptr;
    QCheckBox *m_keepCsCheck = nullptr;
    QPushButton *m_rstLowBtn = nullptr;
    QPushButton *m_rstHighBtn = nullptr;
    QPushButton *m_csLowBtn = nullptr;
    QPushButton *m_csHighBtn = nullptr;

    QWidget *m_i2cBar = nullptr;
    QLineEdit *m_i2cAddrEdit = nullptr;
    QPushButton *m_scanBtn = nullptr;

    QComboBox *m_presetCombo = nullptr;
    QPushButton *m_savePresetBtn = nullptr;
    QPushButton *m_delPresetBtn = nullptr;

    QLineEdit *m_txEdit = nullptr;
    QSpinBox *m_rxSpin = nullptr;
    QPushButton *m_xferBtn = nullptr;

    QPlainTextEdit *m_logEdit = nullptr;
    QLabel *m_statusLabel = nullptr;
    QPushButton *m_clearLogBtn = nullptr;
    QPushButton *m_closeBtn = nullptr;

    QVector<PresetItem> m_userPresets;
    QByteArray m_pendingTxBytes;
    bool m_busy = false;
    bool m_closedNotified = false;
};

} // namespace CherryLink
