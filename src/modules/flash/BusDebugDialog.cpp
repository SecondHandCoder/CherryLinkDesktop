#include "modules/flash/BusDebugDialog.h"

#include "app/ThemeManager.h"
#include "core/DeviceManager.h"

#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDateTime>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QSettings>
#include <QSpinBox>
#include <QVBoxLayout>

namespace CherryLink
{
namespace
{
QString trFlash(const char *src)
{
    return QCoreApplication::translate("CherryLink::FlashPage", src);
}

QString formatHexPreview(const QByteArray &data)
{
    if (data.isEmpty())
    {
        return QStringLiteral("<empty>");
    }
    QString ascii;
    ascii.reserve(data.size());
    for (unsigned char ch : data)
    {
        ascii.append((ch >= 0x20U && ch <= 0x7EU) ? QChar::fromLatin1(static_cast<char>(ch))
                                                  : QLatin1Char('.'));
    }
    return QStringLiteral("%1  |%2|")
        .arg(QString::fromLatin1(data.toHex(' ').toUpper()), ascii);
}
} // namespace

BusDebugDialog::BusDebugDialog(PinoutMode initialBus, quint32 initialClkHz, QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(trFlash("Generic SPI / I2C Bus Debug Console"));
    resize(760, 560);

    auto *root = new QVBoxLayout(this);
    root->setSpacing(8);

    // Row 1: Bus mode + Clock + Release Bus
    auto *topRow = new QHBoxLayout();
    topRow->setSpacing(8);
    topRow->addWidget(new QLabel(trFlash("Bus:"), this));
    m_busCombo = new QComboBox(this);
    m_busCombo->addItem(QStringLiteral("SPI"), static_cast<int>(PinoutMode::Spi));
    m_busCombo->addItem(QStringLiteral("I2C"), static_cast<int>(PinoutMode::I2c));
    m_busCombo->setCurrentIndex(initialBus == PinoutMode::I2c ? 1 : 0);

    topRow->addWidget(m_busCombo);
    topRow->addWidget(new QLabel(trFlash("Clock:"), this));
    m_clockCombo = new QComboBox(this);
    topRow->addWidget(m_clockCombo);
    topRow->addStretch(1);

    m_releaseBtn = new QPushButton(trFlash("Release Bus (Hi-Z)"), this);
    topRow->addWidget(m_releaseBtn);
    root->addLayout(topRow);

    // Row 2A: SPI manual pin & CS controls
    m_spiBar = new QWidget(this);
    auto *spiRow = new QHBoxLayout(m_spiBar);
    spiRow->setContentsMargins(0, 0, 0, 0);
    spiRow->setSpacing(6);
    m_keepCsCheck = new QCheckBox(trFlash("Keep CS Low After Transfer"), m_spiBar);
    m_rstLowBtn = new QPushButton(trFlash("RESET Low"), m_spiBar);
    m_rstHighBtn = new QPushButton(trFlash("RESET High"), m_spiBar);
    m_csLowBtn = new QPushButton(trFlash("CS Low"), m_spiBar);
    m_csHighBtn = new QPushButton(trFlash("CS High"), m_spiBar);
    spiRow->addWidget(m_keepCsCheck);
    spiRow->addStretch(1);
    spiRow->addWidget(m_rstLowBtn);
    spiRow->addWidget(m_rstHighBtn);
    spiRow->addWidget(m_csLowBtn);
    spiRow->addWidget(m_csHighBtn);
    root->addWidget(m_spiBar);

    // Row 2B: I2C 7-bit addr + Scan Bus
    m_i2cBar = new QWidget(this);
    auto *i2cRow = new QHBoxLayout(m_i2cBar);
    i2cRow->setContentsMargins(0, 0, 0, 0);
    i2cRow->setSpacing(6);
    i2cRow->addWidget(new QLabel(trFlash("7-bit Addr (hex):"), m_i2cBar));
    m_i2cAddrEdit = new QLineEdit(QStringLiteral("0x50"), m_i2cBar);
    m_i2cAddrEdit->setMaximumWidth(80);
    m_scanBtn = new QPushButton(trFlash("Scan I2C Bus (0x08..0x77)"), m_i2cBar);
    i2cRow->addWidget(m_i2cAddrEdit);
    i2cRow->addWidget(m_scanBtn);
    i2cRow->addStretch(1);
    root->addWidget(m_i2cBar);

    // Row 3: Preset templates
    auto *presetRow = new QHBoxLayout();
    presetRow->setSpacing(6);
    presetRow->addWidget(new QLabel(trFlash("Preset:"), this));
    m_presetCombo = new QComboBox(this);
    m_savePresetBtn = new QPushButton(trFlash("Save Preset..."), this);
    m_delPresetBtn = new QPushButton(trFlash("Delete Preset"), this);
    presetRow->addWidget(m_presetCombo, 1);
    presetRow->addWidget(m_savePresetBtn);
    presetRow->addWidget(m_delPresetBtn);
    root->addLayout(presetRow);

    // Row 4: TX Hex + RX Len + Transfer
    auto *xferRow = new QHBoxLayout();
    xferRow->setSpacing(6);
    xferRow->addWidget(new QLabel(trFlash("TX Hex:"), this));
    m_txEdit = new QLineEdit(this);
    m_txEdit->setPlaceholderText(trFlash("e.g. 9F or 03 00 00 00 (empty allowed for I2C read)"));
    xferRow->addWidget(m_txEdit, 1);
    xferRow->addWidget(new QLabel(trFlash("RX Bytes:"), this));
    m_rxSpin = new QSpinBox(this);
    m_rxSpin->setRange(0, 496);
    m_rxSpin->setValue(3);
    xferRow->addWidget(m_rxSpin);
    m_xferBtn = new QPushButton(trFlash("Transfer"), this);
    m_xferBtn->setProperty("variant", QStringLiteral("primary"));
    xferRow->addWidget(m_xferBtn);
    root->addLayout(xferRow);

    // Row 5: Log console
    m_logEdit = new QPlainTextEdit(this);
    m_logEdit->setReadOnly(true);
    m_logEdit->setFont(QFont(QStringLiteral("Consolas"), 10));
    root->addWidget(m_logEdit, 1);

    // Row 6: Status + Clear + Close
    auto *bottomRow = new QHBoxLayout();
    m_statusLabel = new QLabel(trFlash("Ready (CN1 switches automatically on first transfer)."), this);
    m_statusLabel->setWordWrap(true);
    m_clearLogBtn = new QPushButton(trFlash("Clear Log"), this);
    m_closeBtn = new QPushButton(trFlash("Close"), this);
    bottomRow->addWidget(m_statusLabel, 1);
    bottomRow->addWidget(m_clearLogBtn);
    bottomRow->addWidget(m_closeBtn);
    root->addLayout(bottomRow);

    rebuildClockList(currentBusMode(), initialClkHz);
    updateBusControlsVisibility();
    loadPresets();
    refreshPresetCombo();

    // Connections
    connect(m_busCombo, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int) {
        rebuildClockList(currentBusMode());
        updateBusControlsVisibility();
        refreshPresetCombo();
    });
    connect(m_releaseBtn, &QPushButton::clicked, this, [this]() {
        DeviceManager::instance().runBusDebugClose();
    });

    auto sendPin = [this](uint8_t mask, uint8_t val, const QString &label) {
        setBusy(true);
        appendLogLine(label);
        DeviceManager::instance().runBusDebugSetPin(currentBusMode(), currentClockHz(), mask, val);
    };
    connect(m_rstLowBtn, &QPushButton::clicked, this, [sendPin]() {
        sendPin(0x01U, 0x00U, QStringLiteral("[PIN] RESET -> LOW"));
    });
    connect(m_rstHighBtn, &QPushButton::clicked, this, [sendPin]() {
        sendPin(0x01U, 0x01U, QStringLiteral("[PIN] RESET -> HIGH (Hi-Z)"));
    });
    connect(m_csLowBtn, &QPushButton::clicked, this, [sendPin]() {
        sendPin(0x02U, 0x00U, QStringLiteral("[PIN] CS# -> LOW"));
    });
    connect(m_csHighBtn, &QPushButton::clicked, this, [sendPin]() {
        sendPin(0x02U, 0x02U, QStringLiteral("[PIN] CS# -> HIGH"));
    });

    connect(m_scanBtn, &QPushButton::clicked, this, [this]() {
        setBusy(true);
        appendLogLine(QStringLiteral("[I2C SCAN] 0x08..0x77 @ %1 Hz").arg(currentClockHz()));
        DeviceManager::instance().runI2cScanBus(currentClockHz());
    });

    connect(m_xferBtn, &QPushButton::clicked, this, [this]() {
        QByteArray txBytes;
        QString parseErr;
        if (!parseTxHex(txBytes, parseErr))
        {
            QMessageBox::warning(this, trFlash("Invalid Hex"), parseErr);
            return;
        }
        const uint16_t rxLen = static_cast<uint16_t>(m_rxSpin->value());
        if (currentBusMode() == PinoutMode::Spi)
        {
            if (txBytes.isEmpty() && rxLen == 0U)
            {
                QMessageBox::information(this, trFlash("Empty Transfer"),
                                         trFlash("Enter TX bytes or set RX Bytes > 0."));
                return;
            }
            m_pendingTxBytes = txBytes;
            setBusy(true);
            appendLogLine(QStringLiteral("[SPI TX] (%1 B) %2 | RX=%3 | CS=%4")
                              .arg(txBytes.size())
                              .arg(txBytes.isEmpty()
                                       ? QStringLiteral("<none>")
                                       : QString::fromLatin1(txBytes.toHex(' ').toUpper()))
                              .arg(rxLen)
                              .arg(m_keepCsCheck->isChecked() ? QStringLiteral("KEEP_LOW")
                                                              : QStringLiteral("AUTO")));
            DeviceManager::instance().runBusDebugSpiXfer(
                currentClockHz(), m_keepCsCheck->isChecked(), txBytes, rxLen);
        }
        else
        {
            uint8_t dev7b = 0U;
            if (!parseI2cAddr(dev7b))
            {
                QMessageBox::warning(this, trFlash("Invalid I2C Address"),
                                     trFlash("Enter a valid 7-bit I2C hex address (0x03..0x77)."));
                return;
            }
            m_pendingTxBytes = txBytes;
            setBusy(true);
            appendLogLine(QStringLiteral("[I2C 0x%1 TX] (%2 B) %3 | RX=%4")
                              .arg(dev7b, 2, 16, QLatin1Char('0'))
                              .toUpper()
                              .arg(txBytes.size())
                              .arg(txBytes.isEmpty()
                                       ? QStringLiteral("<addr-only/read>")
                                       : QString::fromLatin1(txBytes.toHex(' ').toUpper()))
                              .arg(rxLen));
            DeviceManager::instance().runBusDebugI2cXfer(currentClockHz(), dev7b, txBytes, rxLen);
        }
    });

    connect(m_txEdit, &QLineEdit::returnPressed, m_xferBtn, &QPushButton::click);

    connect(m_presetCombo, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int idx) {
        if (idx <= 0)
        {
            return;
        }
        const QVariant v = m_presetCombo->itemData(idx);
        if (!v.isValid())
        {
            return;
        }
        const QJsonObject obj = QJsonDocument::fromJson(v.toByteArray()).object();
        const bool isI2c = obj.value(QStringLiteral("isI2c")).toBool();
        m_busCombo->setCurrentIndex(isI2c ? 1 : 0);
        if (isI2c)
        {
            m_i2cAddrEdit->setText(
                QStringLiteral("0x%1")
                    .arg(obj.value(QStringLiteral("i2cAddr")).toInt(0x50), 2, 16, QLatin1Char('0'))
                    .toUpper());
        }
        else
        {
            m_keepCsCheck->setChecked(obj.value(QStringLiteral("keepCs")).toBool(false));
        }
        m_txEdit->setText(obj.value(QStringLiteral("txHex")).toString());
        m_rxSpin->setValue(qBound(0, obj.value(QStringLiteral("rxLen")).toInt(0), 496));
    });

    connect(m_savePresetBtn, &QPushButton::clicked, this, [this]() {
        bool ok = false;
        const QString name = QInputDialog::getText(
            this, trFlash("Save Bus Debug Preset"), trFlash("Preset Name:"),
            QLineEdit::Normal, QString(), &ok);
        const QString trimmed = name.trimmed();
        if (!ok || trimmed.isEmpty())
        {
            return;
        }
        PresetItem item;
        item.name = trimmed;
        item.isI2c = (currentBusMode() == PinoutMode::I2c);
        uint8_t addr = 0x50U;
        if (parseI2cAddr(addr))
        {
            item.i2cAddr = addr;
        }
        item.txHex = m_txEdit->text().trimmed();
        item.rxLen = m_rxSpin->value();
        item.keepCs = m_keepCsCheck->isChecked();

        bool replaced = false;
        for (int i = 0; i < m_userPresets.size(); ++i)
        {
            if (m_userPresets[i].name == item.name)
            {
                m_userPresets[i] = item;
                replaced = true;
                break;
            }
        }
        if (!replaced)
        {
            m_userPresets.push_back(item);
        }
        saveUserPresets();
        refreshPresetCombo(item.name);
    });

    connect(m_delPresetBtn, &QPushButton::clicked, this, [this]() {
        const QString name = m_presetCombo->currentText();
        for (int i = 0; i < m_userPresets.size(); ++i)
        {
            if (m_userPresets[i].name == name)
            {
                m_userPresets.removeAt(i);
                saveUserPresets();
                refreshPresetCombo();
                return;
            }
        }
        QMessageBox::information(this, trFlash("Built-in Preset"),
                                 trFlash("Only custom saved presets can be deleted."));
    });

    connect(m_clearLogBtn, &QPushButton::clicked, m_logEdit, &QPlainTextEdit::clear);
    connect(m_closeBtn, &QPushButton::clicked, this, &QDialog::accept);

    auto &dm = DeviceManager::instance();
    connect(&dm, &DeviceManager::busDebugXferFinished, this,
            [this](bool ok, const QByteArray &rxData, const QString &message) {
                setBusy(false);
                const ThemePalette &pal = ThemeManager::instance().palette();
                m_statusLabel->setStyleSheet(QStringLiteral("color: %1; font-weight: 600;")
                                                 .arg(ok ? pal.success.name() : pal.danger.name()));
                m_statusLabel->setText(message);
                if (ok)
                {
                    appendLogLine(QStringLiteral("[RX] (%1 B) %2")
                                      .arg(rxData.size())
                                      .arg(formatHexPreview(rxData)));
                }
                else
                {
                    appendLogLine(QStringLiteral("[ERR] %1").arg(message));
                }
            });

    connect(&dm, &DeviceManager::busDebugPinFinished, this,
            [this](bool ok, const QString &message) {
                setBusy(false);
                const ThemePalette &pal = ThemeManager::instance().palette();
                m_statusLabel->setStyleSheet(QStringLiteral("color: %1; font-weight: 600;")
                                                 .arg(ok ? pal.success.name() : pal.danger.name()));
                m_statusLabel->setText(message);
                if (!ok)
                {
                    appendLogLine(QStringLiteral("[PIN ERR] %1").arg(message));
                }
            });

    connect(&dm, &DeviceManager::i2cScanBusFinished, this,
            [this](bool ok, const QVector<quint8> &addrs, const QString &message) {
                setBusy(false);
                const ThemePalette &pal = ThemeManager::instance().palette();
                m_statusLabel->setStyleSheet(QStringLiteral("color: %1; font-weight: 600;")
                                                 .arg(ok ? pal.success.name() : pal.danger.name()));
                m_statusLabel->setText(message);
                if (ok)
                {
                    if (addrs.isEmpty())
                    {
                        appendLogLine(QStringLiteral("[I2C SCAN] No devices ACKed."));
                    }
                    else
                    {
                        QStringList list;
                        for (quint8 a : addrs)
                        {
                            list.push_back(
                                QStringLiteral("0x%1").arg(a, 2, 16, QLatin1Char('0')).toUpper());
                        }
                        appendLogLine(QStringLiteral("[I2C SCAN] ACK: %1")
                                          .arg(list.join(QStringLiteral(", "))));
                        m_i2cAddrEdit->setText(list.first());
                    }
                }
                else
                {
                    appendLogLine(QStringLiteral("[I2C SCAN ERR] %1").arg(message));
                }
            });

    connect(&dm, &DeviceManager::busDebugClosed, this, [this]() {
        const ThemePalette &pal = ThemeManager::instance().palette();
        m_statusLabel->setStyleSheet(QStringLiteral("color: %1;").arg(pal.textMuted.name()));
        m_statusLabel->setText(trFlash("Bus released (CN1 Hi-Z)."));
        appendLogLine(QStringLiteral("[BUS] Released to Hi-Z"));
    });
}

BusDebugDialog::~BusDebugDialog()
{
    if (!m_closedNotified)
    {
        m_closedNotified = true;
        DeviceManager::instance().runBusDebugClose();
    }
}

void BusDebugDialog::done(int result)
{
    if (!m_closedNotified)
    {
        m_closedNotified = true;
        DeviceManager::instance().runBusDebugClose();
    }
    QDialog::done(result);
}

PinoutMode BusDebugDialog::currentBusMode() const
{
    return static_cast<PinoutMode>(m_busCombo->currentData().toInt());
}

quint32 BusDebugDialog::currentClockHz() const
{
    return m_clockCombo->currentData().toUInt();
}

void BusDebugDialog::rebuildClockList(PinoutMode mode, quint32 preferredHz)
{
    m_clockCombo->clear();
    if (mode == PinoutMode::I2c)
    {
        m_clockCombo->addItem(QStringLiteral("400 kHz"), 400000U);
        m_clockCombo->addItem(QStringLiteral("200 kHz"), 200000U);
        m_clockCombo->addItem(QStringLiteral("100 kHz"), 100000U);
        m_clockCombo->addItem(QStringLiteral("50 kHz"), 50000U);
        m_clockCombo->addItem(QStringLiteral("20 kHz"), 20000U);
        m_clockCombo->setCurrentIndex(2);
    }
    else
    {
        m_clockCombo->addItem(QStringLiteral("18 MHz"), 18000000U);
        m_clockCombo->addItem(QStringLiteral("9 MHz"), 9000000U);
        m_clockCombo->addItem(QStringLiteral("4.5 MHz"), 4500000U);
        m_clockCombo->addItem(QStringLiteral("2.25 MHz"), 2250000U);
        m_clockCombo->addItem(QStringLiteral("1.125 MHz"), 1125000U);
        m_clockCombo->addItem(QStringLiteral("562.5 kHz"), 562500U);
        m_clockCombo->setCurrentIndex(2);
    }
    if (preferredHz > 0U)
    {
        const int idx = m_clockCombo->findData(preferredHz);
        if (idx >= 0)
        {
            m_clockCombo->setCurrentIndex(idx);
        }
    }
}

void BusDebugDialog::updateBusControlsVisibility()
{
    const bool isI2c = (currentBusMode() == PinoutMode::I2c);
    m_spiBar->setVisible(!isI2c);
    m_i2cBar->setVisible(isI2c);
}

void BusDebugDialog::loadPresets()
{
    m_userPresets.clear();
    QSettings settings(QStringLiteral("SecondHandCoder"), QStringLiteral("CherryLinkDesktop"));
    const QByteArray json = settings.value(QStringLiteral("BusDebug/Presets")).toByteArray();
    if (json.isEmpty())
    {
        return;
    }
    const QJsonArray arr = QJsonDocument::fromJson(json).array();
    for (const QJsonValue &v : arr)
    {
        const QJsonObject o = v.toObject();
        PresetItem item;
        item.name = o.value(QStringLiteral("name")).toString();
        item.isI2c = o.value(QStringLiteral("isI2c")).toBool();
        item.i2cAddr = static_cast<quint8>(o.value(QStringLiteral("i2cAddr")).toInt(0x50));
        item.txHex = o.value(QStringLiteral("txHex")).toString();
        item.rxLen = o.value(QStringLiteral("rxLen")).toInt(0);
        item.keepCs = o.value(QStringLiteral("keepCs")).toBool(false);
        if (!item.name.isEmpty())
        {
            m_userPresets.push_back(item);
        }
    }
}

void BusDebugDialog::saveUserPresets() const
{
    QJsonArray arr;
    for (const PresetItem &item : m_userPresets)
    {
        QJsonObject o;
        o[QStringLiteral("name")] = item.name;
        o[QStringLiteral("isI2c")] = item.isI2c;
        o[QStringLiteral("i2cAddr")] = static_cast<int>(item.i2cAddr);
        o[QStringLiteral("txHex")] = item.txHex;
        o[QStringLiteral("rxLen")] = item.rxLen;
        o[QStringLiteral("keepCs")] = item.keepCs;
        arr.append(o);
    }
    QSettings settings(QStringLiteral("SecondHandCoder"), QStringLiteral("CherryLinkDesktop"));
    settings.setValue(QStringLiteral("BusDebug/Presets"),
                      QJsonDocument(arr).toJson(QJsonDocument::Compact));
}

void BusDebugDialog::refreshPresetCombo(const QString &selectName)
{
    m_presetCombo->blockSignals(true);
    m_presetCombo->clear();
    m_presetCombo->addItem(trFlash("-- Select Preset --"));

    auto addPresetObj = [this](const PresetItem &item) {
        QJsonObject o;
        o[QStringLiteral("isI2c")] = item.isI2c;
        o[QStringLiteral("i2cAddr")] = static_cast<int>(item.i2cAddr);
        o[QStringLiteral("txHex")] = item.txHex;
        o[QStringLiteral("rxLen")] = item.rxLen;
        o[QStringLiteral("keepCs")] = item.keepCs;
        m_presetCombo->addItem(item.name, QJsonDocument(o).toJson(QJsonDocument::Compact));
    };

    const QVector<PresetItem> builtins = {
        {trFlash("SPI: Read JEDEC ID (9F)"), false, 0x50U, QStringLiteral("9F"), 3, false},
        {trFlash("SPI: Read SR1 (05)"), false, 0x50U, QStringLiteral("05"), 1, false},
        {trFlash("SPI: Read SFDP Header (5A)"), false, 0x50U, QStringLiteral("5A 00 00 00 00"), 16, false},
        {trFlash("SPI: Read 64-bit UID (4B)"), false, 0x50U, QStringLiteral("4B 00 00 00 00"), 8, false},
        {trFlash("I2C: AT24C02 Read 16B @ 0x00"), true, 0x50U, QStringLiteral("00"), 16, false},
        {trFlash("I2C: AT24C64 Read 16B @ 0x0000"), true, 0x50U, QStringLiteral("00 00"), 16, false},
    };
    for (const PresetItem &p : builtins)
    {
        addPresetObj(p);
    }
    for (const PresetItem &p : m_userPresets)
    {
        addPresetObj(p);
    }

    if (!selectName.isEmpty())
    {
        const int idx = m_presetCombo->findText(selectName);
        if (idx >= 0)
        {
            m_presetCombo->setCurrentIndex(idx);
        }
    }
    m_presetCombo->blockSignals(false);
}

void BusDebugDialog::setBusy(bool busy)
{
    m_busy = busy;
    m_busCombo->setEnabled(!busy);
    m_clockCombo->setEnabled(!busy);
    m_releaseBtn->setEnabled(!busy);
    m_spiBar->setEnabled(!busy);
    m_i2cBar->setEnabled(!busy);
    m_xferBtn->setEnabled(!busy);
}

void BusDebugDialog::appendLogLine(const QString &line)
{
    const QString ts = QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss.zzz"));
    m_logEdit->appendPlainText(QStringLiteral("[%1] %2").arg(ts, line));
}

bool BusDebugDialog::parseTxHex(QByteArray &outBytes, QString &errOut) const
{
    outBytes.clear();
    QString raw = m_txEdit->text().trimmed();
    if (raw.isEmpty())
    {
        return true;
    }
    raw.remove(QRegularExpression(QStringLiteral("0x"), QRegularExpression::CaseInsensitiveOption));
    raw.remove(QRegularExpression(QStringLiteral("[\\s,;:\\-]+")));
    if (raw.isEmpty())
    {
        return true;
    }
    if ((raw.size() % 2) != 0)
    {
        errOut = trFlash("TX hex string must have an even number of hex digits.");
        return false;
    }
    for (QChar ch : raw)
    {
        if (!ch.isDigit() &&
            !(ch.toLower() >= QLatin1Char('a') && ch.toLower() <= QLatin1Char('f')))
        {
            errOut = trFlash("TX hex string contains non-hex characters.");
            return false;
        }
    }
    outBytes = QByteArray::fromHex(raw.toLatin1());
    if (outBytes.size() > 496)
    {
        errOut = trFlash("TX payload exceeds 496-byte firmware packet limit.");
        return false;
    }
    return true;
}

bool BusDebugDialog::parseI2cAddr(uint8_t &addrOut) const
{
    const QString s = m_i2cAddrEdit->text().trimmed();
    bool ok = false;
    const uint val = s.toUInt(&ok, 16);
    if (!ok || val < 0x03U || val > 0x77U)
    {
        return false;
    }
    addrOut = static_cast<uint8_t>(val);
    return true;
}

} // namespace CherryLink
