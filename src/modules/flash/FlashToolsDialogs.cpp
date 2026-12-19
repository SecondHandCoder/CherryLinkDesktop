#include "modules/flash/FlashToolsDialogs.h"

#include "app/ThemeManager.h"
#include "core/AppConfig.h"
#include "core/DeviceManager.h"
#include "modules/flash/HexDocument.h"
#include "protocol/ProgrammerProtocol.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>

namespace CherryLink
{
namespace
{
QString trFlash(const char *src)
{
    return QCoreApplication::translate("CherryLink::FlashPage", src);
}

QString formatHexLines(const QByteArray &data)
{
    QStringList lines;
    for (int off = 0; off < data.size(); off += 16)
    {
        const QByteArray slice = data.mid(off, 16);
        lines.push_back(QString::fromLatin1(slice.toHex(' ').toUpper()));
    }
    return lines.join(QLatin1Char('\n'));
}
} // namespace

FlashDiffDialog::FlashDiffDialog(const QByteArray &bufA,
                                 uint32_t baseAddrA,
                                 const QByteArray &lastChipRead,
                                 uint32_t lastChipBase,
                                 std::function<void(uint32_t)> jumpCallback,
                                 QWidget *parent)
    : QDialog(parent)
    , m_bufA(bufA)
    , m_baseA(baseAddrA)
    , m_lastChipRead(lastChipRead)
    , m_lastChipBase(lastChipBase)
    , m_jumpCallback(std::move(jumpCallback))
{
    setWindowTitle(trFlash("Buffer / Chip Data Diff"));
    resize(680, 520);

    auto *root = new QVBoxLayout(this);
    root->setSpacing(8);

    auto *topRow = new QHBoxLayout();
    m_loadFileBtn = new QPushButton(trFlash("Load Compare File..."), this);
    m_useChipBtn = new QPushButton(trFlash("Use Last Chip Readout"), this);
    m_useChipBtn->setEnabled(!m_lastChipRead.isEmpty());
    m_jumpBtn = new QPushButton(trFlash("Jump to Selected Offset"), this);
    m_jumpBtn->setEnabled(false);
    auto *closeBtn = new QPushButton(trFlash("Close"), this);

    topRow->addWidget(m_loadFileBtn);
    topRow->addWidget(m_useChipBtn);
    topRow->addStretch(1);
    topRow->addWidget(m_jumpBtn);
    topRow->addWidget(closeBtn);
    root->addLayout(topRow);

    m_summaryLabel = new QLabel(trFlash("Select a compare file or use last chip readout."), this);
    m_summaryLabel->setWordWrap(true);
    root->addWidget(m_summaryLabel);

    m_table = new QTableWidget(0, 4, this);
    m_table->setHorizontalHeaderLabels(
        {trFlash("Offset"), trFlash("Buffer A"), trFlash("Compare B"), QStringLiteral("XOR")});
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->verticalHeader()->setVisible(false);
    root->addWidget(m_table, 1);

    connect(m_loadFileBtn, &QPushButton::clicked, this, [this]() {
        const QString path = QFileDialog::getOpenFileName(
            this, trFlash("Load Compare File"),
            AppConfig::instance().lastDir(QStringLiteral("flash")),
            trFlash("Firmware & Image Files (*.bin *.hex *.ihex *.ihx *.srec *.s19 *.s28 *.s37 *.mot);;"
                    "Binary (*.bin);;Intel HEX (*.hex *.ihex *.ihx);;"
                    "Motorola S-Record (*.srec *.s19 *.s28 *.s37 *.mot);;All Files (*.*)"));
        if (path.isEmpty())
        {
            return;
        }
        AppConfig::instance().setLastDirFromFile(QStringLiteral("flash"), path);
        HexDocument doc;
        QString err;
        uint32_t baseB = 0U;
        if (!doc.loadFromFile(path, 0U, &err, &baseB))
        {
            QMessageBox::warning(this, trFlash("Load Failed"), err);
            return;
        }
        m_bufB = doc.bytes();
        m_baseB = baseB;
        m_sourceBName = QFileInfo(path).fileName();
        runComparison();
    });

    connect(m_useChipBtn, &QPushButton::clicked, this, [this]() {
        m_bufB = m_lastChipRead;
        m_baseB = m_lastChipBase;
        m_sourceBName = trFlash("Last Chip Readout");
        runComparison();
    });

    auto jumpCurrent = [this]() {
        const int row = m_table->currentRow();
        if (row < 0 || !m_jumpCallback)
        {
            return;
        }
        bool ok = false;
        const uint32_t phys = m_table->item(row, 0)->data(Qt::UserRole).toUInt(&ok);
        if (ok)
        {
            m_jumpCallback(phys);
        }
    };
    connect(m_jumpBtn, &QPushButton::clicked, this, jumpCurrent);
    connect(m_table, &QTableWidget::cellDoubleClicked, this, [jumpCurrent](int, int) {
        jumpCurrent();
    });
    connect(m_table, &QTableWidget::itemSelectionChanged, this, [this]() {
        m_jumpBtn->setEnabled(m_table->currentRow() >= 0 && static_cast<bool>(m_jumpCallback));
    });
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);

    if (!m_lastChipRead.isEmpty())
    {
        m_bufB = m_lastChipRead;
        m_baseB = m_lastChipBase;
        m_sourceBName = trFlash("Last Chip Readout");
        runComparison();
    }
}

void FlashDiffDialog::runComparison()
{
    m_table->setRowCount(0);
    m_jumpBtn->setEnabled(false);

    QVector<ProgrammerProtocol::BufferDiffEntry> entries;
    const uint32_t totalDiff = ProgrammerProtocol::diffBuffers(m_bufA, m_bufB, entries, 2048U);
    const uint32_t crcA = ProgrammerProtocol::calcIeeeCrc32(
        reinterpret_cast<const uint8_t *>(m_bufA.constData()), static_cast<size_t>(m_bufA.size()));
    const uint32_t crcB = ProgrammerProtocol::calcIeeeCrc32(
        reinterpret_cast<const uint8_t *>(m_bufB.constData()), static_cast<size_t>(m_bufB.size()));

    const QString crcAHex = QStringLiteral("%1").arg(crcA, 8, 16, QLatin1Char('0')).toUpper();
    const QString crcBHex = QStringLiteral("%1").arg(crcB, 8, 16, QLatin1Char('0')).toUpper();

    const ThemePalette &pal = ThemeManager::instance().palette();
    m_summaryLabel->setStyleSheet(
        QStringLiteral("color: %1; font-weight: 600;")
            .arg(totalDiff == 0U ? pal.success.name() : pal.danger.name()));
    m_summaryLabel->setText(
        trFlash("Buffer A: %1 B (CRC 0x%2)  |  %3: %4 B (CRC 0x%5)  |  Diff: %6 byte(s)%7")
            .arg(m_bufA.size())
            .arg(crcAHex, m_sourceBName)
            .arg(m_bufB.size())
            .arg(crcBHex)
            .arg(totalDiff)
            .arg(totalDiff > static_cast<uint32_t>(entries.size())
                     ? trFlash(" (showing first %1)").arg(entries.size())
                     : QString()));

    m_table->setRowCount(entries.size());
    for (int i = 0; i < entries.size(); ++i)
    {
        const auto &e = entries[i];
        const uint32_t phys = m_baseA + e.offset;
        auto *offItem = new QTableWidgetItem(
            QStringLiteral("0x%1").arg(phys, 8, 16, QLatin1Char('0')).toUpper());
        offItem->setData(Qt::UserRole, static_cast<quint32>(phys));
        auto *aItem = new QTableWidgetItem(
            e.aValid ? QStringLiteral("0x%1").arg(e.a, 2, 16, QLatin1Char('0')).toUpper()
                     : QStringLiteral("--"));
        auto *bItem = new QTableWidgetItem(
            e.bValid ? QStringLiteral("0x%1").arg(e.b, 2, 16, QLatin1Char('0')).toUpper()
                     : QStringLiteral("--"));
        auto *xItem = new QTableWidgetItem(
            (e.aValid && e.bValid)
                ? QStringLiteral("0x%1").arg(e.a ^ e.b, 2, 16, QLatin1Char('0')).toUpper()
                : QStringLiteral("--"));
        m_table->setItem(i, 0, offItem);
        m_table->setItem(i, 1, aItem);
        m_table->setItem(i, 2, bItem);
        m_table->setItem(i, 3, xItem);
    }
}

FlashSecurityDialog::FlashSecurityDialog(const ChipEntry &chip, quint32 clkHz, QWidget *parent)
    : QDialog(parent)
    , m_chip(chip)
    , m_clkHz(clkHz)
{
    setWindowTitle(trFlash("SPI Flash UID & Security Registers (OTP)"));
    resize(660, 520);

    auto *root = new QVBoxLayout(this);
    root->setSpacing(8);

    auto *title = new QLabel(
        trFlash("Target: %1 (%2) — 64-bit UID (0x4B) & Security Registers #1..#3 (0x48)")
            .arg(m_chip.name, m_chip.vendor),
        this);
    title->setWordWrap(true);
    root->addWidget(title);

    auto *uidRow = new QHBoxLayout();
    uidRow->addWidget(new QLabel(trFlash("Unique ID (0x4B):"), this));
    m_uidEdit = new QLineEdit(this);
    m_uidEdit->setReadOnly(true);
    m_uidEdit->setFont(QFont(QStringLiteral("Consolas"), 10));
    m_copyUidBtn = new QPushButton(trFlash("Copy UID"), this);
    uidRow->addWidget(m_uidEdit, 1);
    uidRow->addWidget(m_copyUidBtn);
    root->addLayout(uidRow);

    auto *regRow = new QHBoxLayout();
    regRow->addWidget(new QLabel(trFlash("Register:"), this));
    m_regCombo = new QComboBox(this);
    m_regCombo->addItem(QStringLiteral("Security Reg #1 (0x001000)"), 1);
    m_regCombo->addItem(QStringLiteral("Security Reg #2 (0x002000)"), 2);
    m_regCombo->addItem(QStringLiteral("Security Reg #3 (0x003000)"), 3);
    m_loadBinBtn = new QPushButton(trFlash("Load .bin..."), this);
    m_saveBinBtn = new QPushButton(trFlash("Save .bin..."), this);
    regRow->addWidget(m_regCombo, 1);
    regRow->addWidget(m_loadBinBtn);
    regRow->addWidget(m_saveBinBtn);
    root->addLayout(regRow);

    m_hexEdit = new QPlainTextEdit(this);
    m_hexEdit->setFont(QFont(QStringLiteral("Consolas"), 10));
    m_hexEdit->setPlaceholderText(trFlash("256-byte hex payload (up to 256 bytes)..."));
    root->addWidget(m_hexEdit, 1);

    auto *warnLabel = new QLabel(
        trFlash("Warning: Security Registers become permanently read-only once LB1..LB3 are locked in SR2."),
        this);
    warnLabel->setObjectName(QStringLiteral("MutedLabel"));
    warnLabel->setWordWrap(true);
    root->addWidget(warnLabel);

    m_statusLabel = new QLabel(trFlash("Reading UID & Security Registers..."), this);
    m_statusLabel->setWordWrap(true);
    root->addWidget(m_statusLabel);

    auto *btnRow = new QHBoxLayout();
    m_readBtn = new QPushButton(trFlash("Read All"), this);
    m_eraseBtn = new QPushButton(trFlash("Erase Reg (0x44)"), this);
    m_eraseBtn->setProperty("variant", QStringLiteral("danger"));
    m_progBtn = new QPushButton(trFlash("Program Reg (0x42)"), this);
    m_progBtn->setProperty("variant", QStringLiteral("primary"));
    m_closeBtn = new QPushButton(trFlash("Close"), this);
    btnRow->addWidget(m_readBtn);
    btnRow->addWidget(m_eraseBtn);
    btnRow->addWidget(m_progBtn);
    btnRow->addStretch(1);
    btnRow->addWidget(m_closeBtn);
    root->addLayout(btnRow);

    connect(m_copyUidBtn, &QPushButton::clicked, this, [this]() {
        if (QClipboard *cb = QApplication::clipboard())
        {
            cb->setText(m_uidEdit->text());
        }
    });
    connect(m_regCombo, qOverload<int>(&QComboBox::currentIndexChanged), this,
            [this](int) { displayCurrentReg(); });

    connect(m_loadBinBtn, &QPushButton::clicked, this, [this]() {
        const QString path = QFileDialog::getOpenFileName(
            this, trFlash("Load Security Register Data"),
            AppConfig::instance().lastDir(QStringLiteral("flash")),
            trFlash("Binary File (*.bin);;All Files (*.*)"));
        if (path.isEmpty())
        {
            return;
        }
        AppConfig::instance().setLastDirFromFile(QStringLiteral("flash"), path);
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly))
        {
            QMessageBox::warning(this, trFlash("Load Failed"), f.errorString());
            return;
        }
        QByteArray data = f.read(256);
        m_hexEdit->setPlainText(formatHexLines(data));
    });

    connect(m_saveBinBtn, &QPushButton::clicked, this, [this]() {
        QByteArray data;
        QString err;
        if (!parseEditorHex(data, err) || data.isEmpty())
        {
            QMessageBox::warning(this, trFlash("Invalid Hex"),
                                 err.isEmpty() ? trFlash("Buffer is empty.") : err);
            return;
        }
        const int regIdx = m_regCombo->currentData().toInt();
        const QString initDir = AppConfig::instance().lastDir(QStringLiteral("flash"));
        const QString defName = QStringLiteral("sec_reg_%1.bin").arg(regIdx);
        const QString defPath = initDir.isEmpty() ? defName : QDir(initDir).filePath(defName);
        const QString path = QFileDialog::getSaveFileName(
            this, trFlash("Save Security Register Data"),
            defPath,
            trFlash("Binary File (*.bin);;All Files (*.*)"));
        if (path.isEmpty())
        {
            return;
        }
        AppConfig::instance().setLastDirFromFile(QStringLiteral("flash"), path);
        QFile f(path);
        if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        {
            QMessageBox::warning(this, trFlash("Save Failed"), f.errorString());
            return;
        }
        f.write(data);
    });

    auto &dm = DeviceManager::instance();
    connect(&dm, &DeviceManager::flashSecurityReadFinished, this,
            [this](bool ok, const QByteArray &uid, const QVector<QByteArray> &regs,
                   const QString &message) {
                setBusy(false);
                const ThemePalette &pal = ThemeManager::instance().palette();
                m_statusLabel->setStyleSheet(QStringLiteral("color: %1; font-weight: 600;")
                                                 .arg(ok ? pal.success.name() : pal.danger.name()));
                if (ok)
                {
                    m_uid = uid;
                    m_regs = regs;
                    m_hasRead = true;
                    const QString uid8 = QString::fromLatin1(uid.left(8).toHex(' ').toUpper());
                    const QString uidFull = QString::fromLatin1(uid.toHex(' ').toUpper());
                    m_uidEdit->setText(uid.size() > 8
                                           ? QStringLiteral("%1  (16B: %2)").arg(uid8, uidFull)
                                           : uidFull);
                    displayCurrentReg();
                    m_statusLabel->setText(trFlash("Read UID & Security Registers #1..#3 OK."));
                }
                else
                {
                    m_statusLabel->setText(message);
                }
            });

    connect(&dm, &DeviceManager::flashSecurityOpFinished, this,
            [this](bool ok, const QString &message) {
                const ThemePalette &pal = ThemeManager::instance().palette();
                m_statusLabel->setStyleSheet(QStringLiteral("color: %1; font-weight: 600;")
                                                 .arg(ok ? pal.success.name() : pal.danger.name()));
                m_statusLabel->setText(message);
                if (ok)
                {
                    setBusy(true, trFlash("Re-reading Security Registers..."));
                    DeviceManager::instance().runFlashReadSecurity(m_chip, m_clkHz);
                }
                else
                {
                    setBusy(false);
                }
            });

    connect(m_readBtn, &QPushButton::clicked, this, [this]() {
        setBusy(true, trFlash("Reading UID & Security Registers..."));
        DeviceManager::instance().runFlashReadSecurity(m_chip, m_clkHz);
    });

    connect(m_eraseBtn, &QPushButton::clicked, this, [this]() {
        const quint8 regIdx = static_cast<quint8>(m_regCombo->currentData().toInt());
        if (QMessageBox::warning(
                this, trFlash("Confirm Erase Security Register"),
                trFlash("Erase Security Register #%1 (0x%2)? This cannot be undone if OTP is not locked.")
                    .arg(regIdx)
                    .arg(ProgrammerProtocol::spiSecurityRegAddr(regIdx), 6, 16, QLatin1Char('0'))
                    .toUpper(),
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
        {
            return;
        }
        setBusy(true, trFlash("Erasing Security Register..."));
        DeviceManager::instance().runFlashEraseSecurityReg(m_chip, m_clkHz, regIdx);
    });

    connect(m_progBtn, &QPushButton::clicked, this, [this]() {
        QByteArray data;
        QString err;
        if (!parseEditorHex(data, err) || data.isEmpty())
        {
            QMessageBox::warning(this, trFlash("Invalid Hex"),
                                 err.isEmpty() ? trFlash("Enter 1..256 hex bytes before programming.") : err);
            return;
        }
        const quint8 regIdx = static_cast<quint8>(m_regCombo->currentData().toInt());
        if (QMessageBox::warning(
                this, trFlash("Confirm Program Security Register"),
                trFlash("Program %1 byte(s) into Security Register #%2? Remember to erase (0x44) first if non-0xFF.")
                    .arg(data.size())
                    .arg(regIdx),
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
        {
            return;
        }
        setBusy(true, trFlash("Programming Security Register..."));
        DeviceManager::instance().runFlashWriteSecurityReg(m_chip, m_clkHz, regIdx, data);
    });

    connect(m_closeBtn, &QPushButton::clicked, this, &QDialog::accept);

    QTimer::singleShot(0, this, [this]() {
        setBusy(true, trFlash("Reading UID & Security Registers..."));
        DeviceManager::instance().runFlashReadSecurity(m_chip, m_clkHz);
    });
}

void FlashSecurityDialog::setBusy(bool busy, const QString &statusText)
{
    m_readBtn->setEnabled(!busy);
    m_eraseBtn->setEnabled(!busy && m_hasRead);
    m_progBtn->setEnabled(!busy && m_hasRead);
    m_loadBinBtn->setEnabled(!busy);
    if (busy && !statusText.isEmpty())
    {
        const ThemePalette &pal = ThemeManager::instance().palette();
        m_statusLabel->setStyleSheet(QStringLiteral("color: %1;").arg(pal.textMuted.name()));
        m_statusLabel->setText(statusText);
    }
}

void FlashSecurityDialog::displayCurrentReg()
{
    const int idx = m_regCombo->currentData().toInt() - 1;
    if (idx >= 0 && idx < m_regs.size())
    {
        m_hexEdit->setPlainText(formatHexLines(m_regs.at(idx)));
    }
}

bool FlashSecurityDialog::parseEditorHex(QByteArray &outBytes, QString &errOut) const
{
    outBytes.clear();
    QString raw = m_hexEdit->toPlainText().trimmed();
    raw.remove(QRegularExpression(QStringLiteral("0x"), QRegularExpression::CaseInsensitiveOption));
    raw.remove(QRegularExpression(QStringLiteral("[\\s,;:\\-]+")));
    if (raw.isEmpty())
    {
        return true;
    }
    if ((raw.size() % 2) != 0)
    {
        errOut = trFlash("Hex text must contain an even number of digits.");
        return false;
    }
    for (QChar ch : raw)
    {
        if (!ch.isDigit() &&
            !(ch.toLower() >= QLatin1Char('a') && ch.toLower() <= QLatin1Char('f')))
        {
            errOut = trFlash("Hex text contains invalid characters.");
            return false;
        }
    }
    outBytes = QByteArray::fromHex(raw.toLatin1());
    if (outBytes.size() > 256)
    {
        errOut = trFlash("Security register payload cannot exceed 256 bytes.");
        return false;
    }
    return true;
}

} // namespace CherryLink
