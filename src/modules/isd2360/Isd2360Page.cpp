#include "modules/isd2360/Isd2360Page.h"

#include "core/AppConfig.h"
#include "core/AppLog.h"
#include "widgets/PinoutDiagramWidget.h"

#include <QAbstractItemView>
#include <QAction>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QPlainTextEdit>
#include <QProcess>
#include <QProgressBar>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QSplitter>
#include <QTabWidget>
#include <QTableWidget>
#include <QTemporaryFile>
#include <QTime>
#include <QUrl>
#include <QUuid>
#include <QVBoxLayout>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mmsystem.h>
#endif

namespace CherryLink
{
namespace
{

QString formatHexByte(uint8_t v)
{
    return QStringLiteral("0x%1").arg(v, 2, 16, QLatin1Char('0')).toUpper();
}

uint8_t parseHexByte(const QString &text, uint8_t fallback)
{
    bool ok = false;
    const QString t = text.trimmed();
    const uint val = t.startsWith(QStringLiteral("0x"), Qt::CaseInsensitive)
                         ? t.mid(2).toUInt(&ok, 16)
                         : t.toUInt(&ok, 16);
    if (!ok || val > 0xFFU)
    {
        return fallback;
    }
    return static_cast<uint8_t>(val);
}

uint16_t parseHexU16(const QString &text, uint16_t fallback)
{
    bool ok = false;
    const QString t = text.trimmed();
    const uint val = t.startsWith(QStringLiteral("0x"), Qt::CaseInsensitive)
                         ? t.mid(2).toUInt(&ok, 16)
                         : t.toUInt(&ok, 16);
    if (!ok || val > 0xFFFFU)
    {
        return fallback;
    }
    return static_cast<uint16_t>(val);
}

uint8_t parseRegAddrCombo(const QComboBox *combo, uint8_t fallback = 0U)
{
    if (!combo)
    {
        return fallback;
    }
    const QString text = combo->currentText().trimmed();
    const int idx = combo->currentIndex();
    if (idx >= 0 && text.compare(combo->itemText(idx).trimmed(), Qt::CaseInsensitive) == 0)
    {
        const QVariant d = combo->itemData(idx);
        if (d.isValid())
        {
            return static_cast<uint8_t>(d.toUInt());
        }
    }
    QString token = text;
    const int paren = token.indexOf(QLatin1Char('('));
    if (paren >= 0)
    {
        token = token.left(paren);
    }
    const int space = token.indexOf(QLatin1Char(' '));
    if (space >= 0)
    {
        token = token.left(space);
    }
    return parseHexByte(token, fallback);
}

bool tryParseRegAddrCombo(const QComboBox *combo, uint8_t &addrOut)
{
    if (!combo)
    {
        return false;
    }
    const QString text = combo->currentText().trimmed();
    if (text.isEmpty())
    {
        return false;
    }
    QString token = text;
    const int paren = token.indexOf(QLatin1Char('('));
    if (paren >= 0)
    {
        token = token.left(paren);
    }
    const int space = token.indexOf(QLatin1Char(' '));
    if (space >= 0)
    {
        token = token.left(space);
    }
    token = token.trimmed();
    if (token.isEmpty())
    {
        return false;
    }
    bool ok = false;
    const uint val = token.startsWith(QStringLiteral("0x"), Qt::CaseInsensitive)
                         ? token.mid(2).toUInt(&ok, 16)
                         : token.toUInt(&ok, 16);
    if (!ok || val > 0xFFU)
    {
        return false;
    }
    addrOut = static_cast<uint8_t>(val);
    return true;
}

void populateRegAddrCombo(QComboBox *combo)
{
    if (!combo)
    {
        return;
    }
    combo->clear();
    for (const IsdNamedReg &reg : Isd2360Image::namedConfigRegisters())
    {
        QString shortLabel = reg.description.trimmed();
        const int paren = shortLabel.indexOf(QLatin1Char('('));
        if (paren >= 0)
        {
            shortLabel = shortLabel.left(paren).trimmed();
        }
        if (shortLabel.isEmpty())
        {
            shortLabel = reg.name;
        }
        const int idx = combo->count();
        combo->addItem(QStringLiteral("%1 (%2)").arg(formatHexByte(reg.addr), shortLabel),
                       reg.addr);
        combo->setItemData(idx, QStringLiteral("%1 - %2").arg(reg.name, reg.description),
                           Qt::ToolTipRole);
    }
}

void syncRegAddrComboText(QComboBox *combo)
{
    if (!combo)
    {
        return;
    }
    uint8_t addr = 0U;
    if (!tryParseRegAddrCombo(combo, addr))
    {
        return;
    }
    const int found = combo->findData(addr);
    QSignalBlocker blocker(combo);
    if (found >= 0)
    {
        combo->setCurrentIndex(found);
        combo->setEditText(combo->itemText(found));
    }
    else
    {
        combo->setEditText(QStringLiteral("%1 (CFG%2)").arg(
            formatHexByte(addr),
            QStringLiteral("%1").arg(addr, 2, 16, QLatin1Char('0')).toUpper()));
    }
}

} // namespace

Isd2360Page::Isd2360Page(QWidget *parent)
    : QWidget(parent)
    , m_project(Isd2360Image::createDefaultProject())
{
    setAcceptDrops(true);
    setupUi();
    retranslateUi();

    m_restoringConfig = true;
    auto &cfg = AppConfig::instance();
    const int clkIdx = m_spiClkCombo->findData(cfg.isdSpiClockHz());
    if (clkIdx >= 0)
    {
        m_spiClkCombo->setCurrentIndex(clkIdx);
    }
    const int flowIdx = m_flowModeCombo->findData(cfg.isdFlowHardware());
    if (flowIdx >= 0)
    {
        m_flowModeCombo->setCurrentIndex(flowIdx);
    }
    m_byteDelaySpin->setValue(cfg.isdByteDelayUs());
    m_byteDelaySpin->setEnabled(!m_flowModeCombo->currentData().toBool());
    const int capIdx = m_capCombo->findData(cfg.isdCapacityBytes());
    if (capIdx >= 0)
    {
        m_capCombo->setCurrentIndex(capIdx);
    }
    m_project.flashCapacityBytes = m_capCombo->currentData().toUInt();
    m_restoringConfig = false;

    refreshVpTable();
    refreshVmList();
    updateImageStats();

    auto &dm = DeviceManager::instance();
    connect(&dm, &DeviceManager::stateChanged, this, &Isd2360Page::onDeviceStateChanged);
    connect(&dm, &DeviceManager::operationLockedChanged, this,
            &Isd2360Page::onOperationLockedChanged);
    connect(&dm, &DeviceManager::isdProgress, this, &Isd2360Page::onIsdProgress);
    connect(&dm, &DeviceManager::isdIdentifyFinished, this, &Isd2360Page::onIsdIdentifyFinished);
    connect(&dm, &DeviceManager::isdEraseFinished, this, &Isd2360Page::onIsdEraseFinished);
    connect(&dm, &DeviceManager::isdWriteFinished, this, &Isd2360Page::onIsdWriteFinished);
    connect(&dm, &DeviceManager::isdReadFinished, this, &Isd2360Page::onIsdReadFinished);
    connect(&dm, &DeviceManager::isdVerifyFinished, this, &Isd2360Page::onIsdVerifyFinished);
    connect(&dm, &DeviceManager::isdControlFinished, this, &Isd2360Page::onIsdControlFinished);

    onDeviceStateChanged(dm.state(), dm.pinoutMode());
    onOperationLockedChanged(dm.isOperationLocked());
    updateActionStates();
}

Isd2360Page::~Isd2360Page()
{
#ifdef Q_OS_WIN
    PlaySoundW(nullptr, nullptr, 0);
#endif
}

void Isd2360Page::setupUi()
{
    auto *outerLayout = new QHBoxLayout(this);
    outerLayout->setContentsMargins(16, 14, 16, 14);
    outerLayout->setSpacing(14);

    auto *leftCol = new QVBoxLayout();
    leftCol->setSpacing(10);

    // Header bar
    auto *headerRow = new QHBoxLayout();
    headerRow->setSpacing(8);
    auto *titleCol = new QVBoxLayout();
    titleCol->setSpacing(2);
    m_titleLabel = new QLabel(this);
    m_titleLabel->setObjectName(QStringLiteral("PageTitle"));
    m_subtitleLabel = new QLabel(this);
    m_subtitleLabel->setObjectName(QStringLiteral("PageSubtitle"));
    titleCol->addWidget(m_titleLabel);
    titleCol->addWidget(m_subtitleLabel);
    headerRow->addLayout(titleCol, 1);

    m_newProjBtn = new QPushButton(this);
    m_openProjBtn = new QPushButton(this);
    m_saveProjBtn = new QPushButton(this);
    m_hidePageBtn = new QPushButton(this);
    m_hidePageBtn->setProperty("variant", QStringLiteral("ghost"));
    headerRow->addWidget(m_newProjBtn);
    headerRow->addWidget(m_openProjBtn);
    headerRow->addWidget(m_saveProjBtn);
    headerRow->addWidget(m_hidePageBtn);
    leftCol->addLayout(headerRow);

    // Top configuration card
    m_optsCard = new QFrame(this);
    m_optsCard->setObjectName(QStringLiteral("CardPanel"));
    auto *optsGrid = new QGridLayout(m_optsCard);
    optsGrid->setContentsMargins(12, 10, 12, 10);
    optsGrid->setHorizontalSpacing(10);
    optsGrid->setVerticalSpacing(6);

    m_spiClkLabel = new QLabel(m_optsCard);
    m_spiClkCombo = new QComboBox(m_optsCard);
    m_spiClkCombo->addItem(QStringLiteral("500 kHz"), 500000U);
    m_spiClkCombo->addItem(QStringLiteral("1.0 MHz"), 1000000U);
    m_spiClkCombo->addItem(QStringLiteral("2.25 MHz (Default)"), 2250000U);
    m_spiClkCombo->addItem(QStringLiteral("4.5 MHz"), 4500000U);
    m_spiClkCombo->addItem(QStringLiteral("9.0 MHz"), 9000000U);
    m_spiClkCombo->setCurrentIndex(2);

    m_flowModeLabel = new QLabel(m_optsCard);
    m_flowModeCombo = new QComboBox(m_optsCard);
    m_flowModeCombo->addItem(QString(), true);
    m_flowModeCombo->addItem(QString(), false);

    m_byteDelayLabel = new QLabel(m_optsCard);
    m_byteDelaySpin = new QSpinBox(m_optsCard);
    m_byteDelaySpin->setRange(4, 200);
    m_byteDelaySpin->setValue(24);
    m_byteDelaySpin->setSuffix(QStringLiteral(" us"));
    m_byteDelaySpin->setEnabled(false);

    m_capLabel = new QLabel(m_optsCard);
    m_capCombo = new QComboBox(m_optsCard);
    m_capCombo->addItem(QStringLiteral("128 KB (32 sectors)"), 128U * 1024U);
    m_capCombo->addItem(QStringLiteral("256 KB (64 sectors)"), 256U * 1024U);
    m_capCombo->addItem(QStringLiteral("512 KB (128 sectors)"), 512U * 1024U);
    m_capCombo->addItem(QStringLiteral("1024 KB (256 sectors)"), 1024U * 1024U);
    m_capCombo->setCurrentIndex(1);

    m_chipIdLabel = new QLabel(m_optsCard);
    m_chipIdLabel->setObjectName(QStringLiteral("SerialStatsLabel"));

    optsGrid->addWidget(m_spiClkLabel, 0, 0);
    optsGrid->addWidget(m_spiClkCombo, 0, 1);
    optsGrid->addWidget(m_flowModeLabel, 0, 2);
    optsGrid->addWidget(m_flowModeCombo, 0, 3);
    optsGrid->addWidget(m_byteDelayLabel, 0, 4);
    optsGrid->addWidget(m_byteDelaySpin, 0, 5);
    optsGrid->addWidget(m_capLabel, 1, 0);
    optsGrid->addWidget(m_capCombo, 1, 1);
    optsGrid->addWidget(m_chipIdLabel, 1, 2, 1, 4);
    leftCol->addWidget(m_optsCard);

    // Main Tabs
    m_tabs = new QTabWidget(this);

    // ---- Tab 1: Voice Prompts ----
    m_vpTab = new QWidget(m_tabs);
    auto *vpLayout = new QVBoxLayout(m_vpTab);
    vpLayout->setContentsMargins(10, 10, 10, 10);
    vpLayout->setSpacing(8);

    auto *vpToolRow = new QHBoxLayout();
    vpToolRow->setSpacing(6);
    m_addWavBtn = new QPushButton(m_vpTab);
    m_addWavBtn->setProperty("variant", QStringLiteral("primary"));
    m_removeVpBtn = new QPushButton(m_vpTab);
    m_vpUpBtn = new QPushButton(m_vpTab);
    m_vpDownBtn = new QPushButton(m_vpTab);
    m_playRawBtn = new QPushButton(m_vpTab);
    m_playDecBtn = new QPushButton(m_vpTab);
    m_stopAudioBtn = new QPushButton(m_vpTab);
    m_normalizeVpBtn = new QPushButton(m_vpTab);
    m_trimSilenceVpBtn = new QPushButton(m_vpTab);
    m_batchAudioBtn = new QPushButton(m_vpTab);
    m_batchAudioBtn->setProperty("variant", QStringLiteral("ghost"));
    m_batchAudioMenu = new QMenu(this);
    m_batchTrimAct = m_batchAudioMenu->addAction(QString());
    m_batchNormAct = m_batchAudioMenu->addAction(QString());
    m_batchBothAct = m_batchAudioMenu->addAction(QString());
    m_batchAudioBtn->setMenu(m_batchAudioMenu);

    vpToolRow->addWidget(m_addWavBtn);
    vpToolRow->addWidget(m_removeVpBtn);
    vpToolRow->addWidget(m_vpUpBtn);
    vpToolRow->addWidget(m_vpDownBtn);
    vpToolRow->addWidget(m_normalizeVpBtn);
    vpToolRow->addWidget(m_trimSilenceVpBtn);
    vpToolRow->addWidget(m_batchAudioBtn);
    vpToolRow->addStretch(1);
    vpToolRow->addWidget(m_playRawBtn);
    vpToolRow->addWidget(m_playDecBtn);
    vpToolRow->addWidget(m_stopAudioBtn);
    vpLayout->addLayout(vpToolRow);

    m_vpTable = new QTableWidget(0, 7, m_vpTab);
    m_vpTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_vpTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_vpTable->verticalHeader()->setVisible(false);
    m_vpTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_vpTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_vpTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_vpTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    m_vpTable->horizontalHeader()->setSectionResizeMode(4, QHeaderView::ResizeToContents);
    m_vpTable->horizontalHeader()->setSectionResizeMode(5, QHeaderView::ResizeToContents);
    m_vpTable->horizontalHeader()->setSectionResizeMode(6, QHeaderView::ResizeToContents);
    vpLayout->addWidget(m_vpTable, 1);
    m_tabs->addTab(m_vpTab, QString());

    // ---- Tab 2: Voice Macros ----
    m_vmTab = new QWidget(m_tabs);
    auto *vmOuter = new QVBoxLayout(m_vmTab);
    vmOuter->setContentsMargins(10, 10, 10, 10);
    vmOuter->setSpacing(8);

    auto *vmSplit = new QSplitter(Qt::Horizontal, m_vmTab);
    auto *vmLeftPane = new QWidget(vmSplit);
    auto *vmLeftLayout = new QVBoxLayout(vmLeftPane);
    vmLeftLayout->setContentsMargins(0, 0, 6, 0);
    vmLeftLayout->setSpacing(6);
    m_vmList = new QListWidget(vmLeftPane);
    m_vmList->setMinimumWidth(160);
    auto *vmLeftBtns = new QHBoxLayout();
    m_addVmBtn = new QPushButton(vmLeftPane);
    m_removeVmBtn = new QPushButton(vmLeftPane);
    vmLeftBtns->addWidget(m_addVmBtn);
    vmLeftBtns->addWidget(m_removeVmBtn);
    vmLeftLayout->addWidget(m_vmList, 1);
    vmLeftLayout->addLayout(vmLeftBtns);

    auto *vmRightPane = new QWidget(vmSplit);
    auto *vmRightLayout = new QVBoxLayout(vmRightPane);
    vmRightLayout->setContentsMargins(6, 0, 0, 0);
    vmRightLayout->setSpacing(6);
    auto *stepBtnRow = new QHBoxLayout();
    m_addStepBtn = new QPushButton(vmRightPane);
    m_removeStepBtn = new QPushButton(vmRightPane);
    m_stepUpBtn = new QPushButton(vmRightPane);
    m_stepDownBtn = new QPushButton(vmRightPane);
    stepBtnRow->addWidget(m_addStepBtn);
    stepBtnRow->addWidget(m_removeStepBtn);
    stepBtnRow->addWidget(m_stepUpBtn);
    stepBtnRow->addWidget(m_stepDownBtn);
    stepBtnRow->addStretch(1);
    vmRightLayout->addLayout(stepBtnRow);

    m_stepTable = new QTableWidget(0, 4, vmRightPane);
    m_stepTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_stepTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_stepTable->verticalHeader()->setVisible(false);
    m_stepTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_stepTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_stepTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    m_stepTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
    vmRightLayout->addWidget(m_stepTable, 1);

    auto *vmHexRow = new QHBoxLayout();
    m_vmHexTitleLabel = new QLabel(vmRightPane);
    m_vmHexEdit = new QLineEdit(vmRightPane);
    m_vmHexEdit->setReadOnly(true);
    vmHexRow->addWidget(m_vmHexTitleLabel);
    vmHexRow->addWidget(m_vmHexEdit, 1);
    vmRightLayout->addLayout(vmHexRow);

    vmSplit->addWidget(vmLeftPane);
    vmSplit->addWidget(vmRightPane);
    vmSplit->setStretchFactor(0, 1);
    vmSplit->setStretchFactor(1, 3);
    vmOuter->addWidget(vmSplit, 1);
    m_tabs->addTab(m_vmTab, QString());

    // ---- Tab 3: Build, Program & Live Control ----
    m_progTab = new QWidget(m_tabs);
    auto *progLayout = new QVBoxLayout(m_progTab);
    progLayout->setContentsMargins(10, 10, 10, 10);
    progLayout->setSpacing(10);

    auto *imgCard = new QFrame(m_progTab);
    imgCard->setObjectName(QStringLiteral("CardPanel"));
    auto *imgLayout = new QVBoxLayout(imgCard);
    imgLayout->setContentsMargins(12, 10, 12, 10);
    imgLayout->setSpacing(8);

    auto *imgCfgRow = new QHBoxLayout();
    m_mpCfgLabel = new QLabel(imgCard);
    m_mpCfgEdit = new QLineEdit(QStringLiteral("0xCF"), imgCard);
    m_mpCfgEdit->setMaximumWidth(76);
    m_pmpLabel = new QLabel(imgCard);
    m_pmpEdit = new QLineEdit(QStringLiteral("0x0000"), imgCard);
    m_pmpEdit->setMaximumWidth(90);
    m_buildBtn = new QPushButton(imgCard);
    m_buildBtn->setProperty("variant", QStringLiteral("primary"));
    m_importMemBtn = new QPushButton(imgCard);
    m_exportMemBtn = new QPushButton(imgCard);
    m_exportBinBtn = new QPushButton(imgCard);
    m_exportHBtn = new QPushButton(imgCard);
    imgCfgRow->addWidget(m_mpCfgLabel);
    imgCfgRow->addWidget(m_mpCfgEdit);
    imgCfgRow->addWidget(m_pmpLabel);
    imgCfgRow->addWidget(m_pmpEdit);
    imgCfgRow->addStretch(1);
    imgCfgRow->addWidget(m_buildBtn);
    imgCfgRow->addWidget(m_importMemBtn);
    imgCfgRow->addWidget(m_exportMemBtn);
    imgCfgRow->addWidget(m_exportBinBtn);
    imgCfgRow->addWidget(m_exportHBtn);
    imgLayout->addLayout(imgCfgRow);

    auto *capRow = new QHBoxLayout();
    m_capUsageLabel = new QLabel(imgCard);
    m_capBar = new QProgressBar(imgCard);
    m_capBar->setTextVisible(true);
    capRow->addWidget(m_capUsageLabel, 1);
    capRow->addWidget(m_capBar, 1);
    imgLayout->addLayout(capRow);
    progLayout->addWidget(imgCard);

    auto *burnCard = new QFrame(m_progTab);
    burnCard->setObjectName(QStringLiteral("CardPanel"));
    auto *burnLayout = new QVBoxLayout(burnCard);
    burnLayout->setContentsMargins(12, 10, 12, 10);
    burnLayout->setSpacing(8);

    auto *burnOptsRow = new QHBoxLayout();
    m_eraseBeforeWriteChk = new QCheckBox(burnCard);
    m_eraseBeforeWriteChk->setChecked(true);
    m_verifyAfterWriteChk = new QCheckBox(burnCard);
    m_verifyAfterWriteChk->setChecked(true);
    burnOptsRow->addWidget(m_eraseBeforeWriteChk);
    burnOptsRow->addWidget(m_verifyAfterWriteChk);
    burnOptsRow->addStretch(1);
    burnLayout->addLayout(burnOptsRow);

    auto *burnBtnsRow = new QHBoxLayout();
    m_identifyBtn = new QPushButton(burnCard);
    m_eraseBtn = new QPushButton(burnCard);
    m_programBtn = new QPushButton(burnCard);
    m_programBtn->setProperty("variant", QStringLiteral("primary"));
    m_verifyBtn = new QPushButton(burnCard);
    m_readbackBtn = new QPushButton(burnCard);
    m_abortBtn = new QPushButton(burnCard);
    m_abortBtn->setProperty("variant", QStringLiteral("danger"));
    burnBtnsRow->addWidget(m_identifyBtn);
    burnBtnsRow->addWidget(m_eraseBtn);
    burnBtnsRow->addWidget(m_programBtn);
    burnBtnsRow->addWidget(m_verifyBtn);
    burnBtnsRow->addWidget(m_readbackBtn);
    burnBtnsRow->addWidget(m_abortBtn);
    burnLayout->addLayout(burnBtnsRow);
    progLayout->addWidget(burnCard);

    m_liveCard = new QFrame(m_progTab);
    m_liveCard->setObjectName(QStringLiteral("CardPanel"));
    auto *liveGrid = new QGridLayout(m_liveCard);
    liveGrid->setContentsMargins(12, 10, 12, 10);
    liveGrid->setHorizontalSpacing(8);
    liveGrid->setVerticalSpacing(6);

    m_pwrUpBtn = new QPushButton(m_liveCard);
    m_pwrDnBtn = new QPushButton(m_liveCard);
    m_resetBtn = new QPushButton(m_liveCard);
    m_stopCmdBtn = new QPushButton(m_liveCard);
    m_statusBtn = new QPushButton(m_liveCard);

    m_liveIdxSpin = new QSpinBox(m_liveCard);
    m_liveIdxSpin->setRange(0, 4095);
    m_playVpCmdBtn = new QPushButton(m_liveCard);
    m_exeVmCmdBtn = new QPushButton(m_liveCard);

    m_regAddrCombo = new QComboBox(m_liveCard);
    m_regAddrCombo->setEditable(true);
    m_regAddrCombo->setMinimumContentsLength(16);
    m_regAddrCombo->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    populateRegAddrCombo(m_regAddrCombo);
    if (QLineEdit *regEdit = m_regAddrCombo->lineEdit())
    {
        connect(regEdit, &QLineEdit::editingFinished, this,
                [this]() { syncRegAddrComboText(m_regAddrCombo); });
    }
    m_regValEdit = new QLineEdit(QStringLiteral("0x00"), m_liveCard);
    m_regValEdit->setMaximumWidth(72);
    m_rdCfgBtn = new QPushButton(m_liveCard);
    m_wrCfgBtn = new QPushButton(m_liveCard);

    liveGrid->addWidget(m_pwrUpBtn, 0, 0);
    liveGrid->addWidget(m_pwrDnBtn, 0, 1);
    liveGrid->addWidget(m_resetBtn, 0, 2);
    liveGrid->addWidget(m_stopCmdBtn, 0, 3);
    liveGrid->addWidget(m_statusBtn, 0, 4);

    liveGrid->addWidget(m_liveIdxSpin, 1, 0);
    liveGrid->addWidget(m_playVpCmdBtn, 1, 1);
    liveGrid->addWidget(m_exeVmCmdBtn, 1, 2);
    liveGrid->addWidget(m_regAddrCombo, 2, 0, 1, 2);
    liveGrid->addWidget(m_regValEdit, 2, 2);
    liveGrid->addWidget(m_rdCfgBtn, 2, 3);
    liveGrid->addWidget(m_wrCfgBtn, 2, 4);
    progLayout->addWidget(m_liveCard);
    progLayout->addStretch(1);

    m_tabs->addTab(m_progTab, QString());
    leftCol->addWidget(m_tabs, 1);

    // Footer progress & log
    auto *footRow = new QHBoxLayout();
    m_progBar = new QProgressBar(this);
    m_progBar->setRange(0, 100);
    m_progBar->setValue(0);
    m_progStageLabel = new QLabel(this);
    m_progStageLabel->setObjectName(QStringLiteral("MutedLabel"));
    footRow->addWidget(m_progBar, 1);
    footRow->addWidget(m_progStageLabel, 1);
    leftCol->addLayout(footRow);

    m_logView = new QPlainTextEdit(this);
    m_logView->setReadOnly(true);
    m_logView->setMaximumHeight(96);
    m_logView->setObjectName(QStringLiteral("TerminalFrame"));
    leftCol->addWidget(m_logView);

    outerLayout->addLayout(leftCol, 1);

    m_pinoutWidget = new PinoutDiagramWidget(this);
    m_pinoutWidget->setMode(PinoutMode::Isd2360);
    outerLayout->addWidget(m_pinoutWidget, 0);

    // Connections
    connect(m_newProjBtn, &QPushButton::clicked, this, &Isd2360Page::onNewProjectClicked);
    connect(m_openProjBtn, &QPushButton::clicked, this, &Isd2360Page::onOpenProjectClicked);
    connect(m_saveProjBtn, &QPushButton::clicked, this, &Isd2360Page::onSaveProjectClicked);
    connect(m_hidePageBtn, &QPushButton::clicked, this, &Isd2360Page::onHidePageClicked);

    connect(m_spiClkCombo, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int) {
        if (!m_restoringConfig)
        {
            AppConfig::instance().setIsdSpiClockHz(m_spiClkCombo->currentData().toUInt());
        }
    });
    connect(m_flowModeCombo, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int) {
        const bool hwFlow = m_flowModeCombo->currentData().toBool();
        m_byteDelaySpin->setEnabled(!hwFlow);
        if (!m_restoringConfig)
        {
            AppConfig::instance().setIsdFlowHardware(hwFlow);
        }
    });
    connect(m_byteDelaySpin, qOverload<int>(&QSpinBox::valueChanged), this, [this](int val) {
        if (!m_restoringConfig)
        {
            AppConfig::instance().setIsdByteDelayUs(val);
        }
    });
    connect(m_capCombo, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int) {
        m_project.flashCapacityBytes = m_capCombo->currentData().toUInt();
        if (!m_restoringConfig)
        {
            AppConfig::instance().setIsdCapacityBytes(m_project.flashCapacityBytes);
        }
        updateImageStats();
    });

    connect(m_addWavBtn, &QPushButton::clicked, this, &Isd2360Page::onAddWavClicked);
    connect(m_vpTable, &QTableWidget::itemChanged, this, [this](QTableWidgetItem *item) {
        if (m_updatingVpTable || !item || item->column() != 1)
        {
            return;
        }
        const int row = item->row();
        if (row >= 0 && row < m_project.vps.size())
        {
            m_project.vps[row].name = item->text().trimmed();
            m_hasBuiltImage = false;
            refreshVmStepsTable();
        }
    });
    connect(m_removeVpBtn, &QPushButton::clicked, this, &Isd2360Page::onRemoveVpClicked);
    connect(m_vpUpBtn, &QPushButton::clicked, this, &Isd2360Page::onMoveVpUpClicked);
    connect(m_vpDownBtn, &QPushButton::clicked, this, &Isd2360Page::onMoveVpDownClicked);
    connect(m_normalizeVpBtn, &QPushButton::clicked, this, &Isd2360Page::onNormalizeVpClicked);
    connect(m_trimSilenceVpBtn, &QPushButton::clicked, this, &Isd2360Page::onTrimSilenceVpClicked);
    connect(m_batchTrimAct, &QAction::triggered, this, [this]() { onBatchAudioProcess(true, false); });
    connect(m_batchNormAct, &QAction::triggered, this, [this]() { onBatchAudioProcess(false, true); });
    connect(m_batchBothAct, &QAction::triggered, this, [this]() { onBatchAudioProcess(true, true); });
    connect(m_playRawBtn, &QPushButton::clicked, this, &Isd2360Page::onPreviewRawClicked);
    connect(m_playDecBtn, &QPushButton::clicked, this, &Isd2360Page::onPreviewDecodedClicked);
    connect(m_stopAudioBtn, &QPushButton::clicked, this, &Isd2360Page::onStopAudioClicked);

    connect(m_vmList, &QListWidget::currentRowChanged, this, &Isd2360Page::onVmSelectionChanged);
    connect(m_addVmBtn, &QPushButton::clicked, this, &Isd2360Page::onAddVmClicked);
    connect(m_removeVmBtn, &QPushButton::clicked, this, &Isd2360Page::onRemoveVmClicked);
    connect(m_addStepBtn, &QPushButton::clicked, this, &Isd2360Page::onAddVmStepClicked);
    connect(m_removeStepBtn, &QPushButton::clicked, this, &Isd2360Page::onRemoveVmStepClicked);
    connect(m_stepUpBtn, &QPushButton::clicked, this, &Isd2360Page::onMoveVmStepUpClicked);
    connect(m_stepDownBtn, &QPushButton::clicked, this, &Isd2360Page::onMoveVmStepDownClicked);

    connect(m_buildBtn, &QPushButton::clicked, this, &Isd2360Page::onBuildImageClicked);
    connect(m_importMemBtn, &QPushButton::clicked, this, &Isd2360Page::onImportMemClicked);
    connect(m_exportMemBtn, &QPushButton::clicked, this, &Isd2360Page::onExportMemClicked);
    connect(m_exportBinBtn, &QPushButton::clicked, this, &Isd2360Page::onExportBinClicked);
    connect(m_exportHBtn, &QPushButton::clicked, this, &Isd2360Page::onExportHeaderClicked);

    connect(m_identifyBtn, &QPushButton::clicked, this, &Isd2360Page::onIdentifyClicked);
    connect(m_eraseBtn, &QPushButton::clicked, this, &Isd2360Page::onEraseClicked);
    connect(m_programBtn, &QPushButton::clicked, this, &Isd2360Page::onProgramClicked);
    connect(m_verifyBtn, &QPushButton::clicked, this, &Isd2360Page::onVerifyClicked);
    connect(m_readbackBtn, &QPushButton::clicked, this, &Isd2360Page::onReadbackClicked);
    connect(m_abortBtn, &QPushButton::clicked, this, &Isd2360Page::onAbortClicked);

    connect(m_pwrUpBtn, &QPushButton::clicked, this,
            [this]() { onCtrlActionClicked(IsdControlAction::PowerUp); });
    connect(m_pwrDnBtn, &QPushButton::clicked, this,
            [this]() { onCtrlActionClicked(IsdControlAction::PowerDown); });
    connect(m_resetBtn, &QPushButton::clicked, this,
            [this]() { onCtrlActionClicked(IsdControlAction::Reset); });
    connect(m_stopCmdBtn, &QPushButton::clicked, this,
            [this]() { onCtrlActionClicked(IsdControlAction::Stop); });
    connect(m_statusBtn, &QPushButton::clicked, this,
            [this]() { onCtrlActionClicked(IsdControlAction::ReadStatus); });
    connect(m_playVpCmdBtn, &QPushButton::clicked, this,
            [this]() { onCtrlActionClicked(IsdControlAction::PlayVp); });
    connect(m_exeVmCmdBtn, &QPushButton::clicked, this,
            [this]() { onCtrlActionClicked(IsdControlAction::ExeVm); });
    connect(m_rdCfgBtn, &QPushButton::clicked, this, &Isd2360Page::onReadCfgClicked);
    connect(m_wrCfgBtn, &QPushButton::clicked, this, &Isd2360Page::onWriteCfgClicked);
}

void Isd2360Page::changeEvent(QEvent *event)
{
    if (event && event->type() == QEvent::LanguageChange)
    {
        retranslateUi();
    }
    QWidget::changeEvent(event);
}

void Isd2360Page::retranslateUi()
{
    m_titleLabel->setText(tr("ISD2360 Voice Studio"));
    m_subtitleLabel->setText(
        tr("Offline WAV compression, Voice Macro authoring, and SPI Mode 3 programming"));
    m_newProjBtn->setText(tr("New"));
    m_openProjBtn->setText(tr("Open Project"));
    m_saveProjBtn->setText(tr("Save Project"));
    m_hidePageBtn->setText(tr("Hide ISD2360"));

    m_spiClkLabel->setText(tr("SPI Clock:"));
    m_spiClkCombo->setItemText(2, tr("2.25 MHz (Default)"));
    m_flowModeLabel->setText(tr("Flow Control:"));
    m_flowModeCombo->setItemText(0, tr("Hardware RDY/BSYB (CN1.11)"));
    m_flowModeCombo->setItemText(1, tr("Software Fixed Delay"));
    m_byteDelayLabel->setText(tr("Write Delay:"));
    m_capLabel->setText(tr("Capacity:"));
    m_capCombo->setItemText(0, tr("128 KB (32 sectors)"));
    m_capCombo->setItemText(1, tr("256 KB (64 sectors)"));
    m_capCombo->setItemText(2, tr("512 KB (128 sectors)"));
    m_capCombo->setItemText(3, tr("1024 KB (256 sectors)"));
    if (!m_chipIdentified)
    {
        m_chipIdLabel->setText(tr("Chip: Not identified"));
    }

    m_tabs->setTabText(0, tr("Voice Prompts (VP)"));
    m_tabs->setTabText(1, tr("Voice Macros (VM)"));
    m_tabs->setTabText(2, tr("Image & Program"));

    m_addWavBtn->setText(tr("Add WAV..."));
    m_removeVpBtn->setText(tr("Remove"));
    m_vpUpBtn->setText(tr("Up"));
    m_vpDownBtn->setText(tr("Down"));
    m_normalizeVpBtn->setText(tr("Normalize (-6 dB)"));
    m_trimSilenceVpBtn->setText(tr("Trim Silence"));
    m_batchAudioBtn->setText(tr("Batch Process"));
    m_batchTrimAct->setText(tr("Trim Silence (All VPs)"));
    m_batchNormAct->setText(tr("Normalize -6 dB (All VPs)"));
    m_batchBothAct->setText(tr("Trim + Normalize (All VPs)"));
    m_playRawBtn->setText(tr("Preview Original"));
    m_playDecBtn->setText(tr("Preview Encoded"));
    m_stopAudioBtn->setText(tr("Stop Audio"));
    m_vpTable->setHorizontalHeaderLabels({tr("Idx"), tr("Name"), tr("Src Hz"),
                                          tr("Target Rate"), tr("Compression"), tr("Size"),
                                          tr("Duration")});

    m_addVmBtn->setText(tr("+ Add VM"));
    m_removeVmBtn->setText(tr("- Remove"));
    m_addStepBtn->setText(tr("+ Add Step"));
    m_removeStepBtn->setText(tr("- Remove Step"));
    m_stepUpBtn->setText(tr("Up"));
    m_stepDownBtn->setText(tr("Down"));
    m_stepTable->setHorizontalHeaderLabels(
        {tr("#"), tr("Instruction"), tr("Param 1"), tr("Param 2")});
    m_vmHexTitleLabel->setText(tr("Compiled Hex:"));

    m_mpCfgLabel->setText(tr("MP_CFG:"));
    m_pmpLabel->setText(tr("PMP:"));
    m_buildBtn->setText(tr("Build Image"));
    m_importMemBtn->setText(tr("Import .mem/.bin"));
    m_exportMemBtn->setText(tr("Export .mem"));
    m_exportBinBtn->setText(tr("Export .bin"));
    m_exportHBtn->setText(tr("Export .h"));

    m_eraseBeforeWriteChk->setText(tr("Chip Erase Before Write"));
    m_verifyAfterWriteChk->setText(tr("Verify On-Chip CRC32"));
    m_identifyBtn->setText(tr("Identify"));
    m_eraseBtn->setText(tr("Chip Erase"));
    m_programBtn->setText(tr("Build & Program"));
    m_verifyBtn->setText(tr("Verify CRC32"));
    m_readbackBtn->setText(tr("Readback"));
    m_abortBtn->setText(tr("Abort"));

    m_pwrUpBtn->setText(tr("PWR_UP"));
    m_pwrDnBtn->setText(tr("PWR_DN"));
    m_resetBtn->setText(tr("RESET"));
    m_stopCmdBtn->setText(tr("STOP"));
    m_statusBtn->setText(tr("READ_STATUS"));
    m_playVpCmdBtn->setText(tr("PLAY_VP (Idx)"));
    m_exeVmCmdBtn->setText(tr("EXE_VM (Idx)"));
    m_rdCfgBtn->setText(tr("RD_CFG"));
    m_wrCfgBtn->setText(tr("WR_CFG"));

    refreshVmList();
    updateImageStats();
}

void Isd2360Page::dragEnterEvent(QDragEnterEvent *event)
{
    if (event->mimeData() && event->mimeData()->hasUrls())
    {
        for (const QUrl &url : event->mimeData()->urls())
        {
            const QString suf = QFileInfo(url.toLocalFile()).suffix().toLower();
            if (suf == QStringLiteral("wav") || suf == QStringLiteral("mem") ||
                suf == QStringLiteral("bin") || suf == QStringLiteral("json"))
            {
                event->acceptProposedAction();
                return;
            }
        }
    }
}

void Isd2360Page::dropEvent(QDropEvent *event)
{
    if (!event->mimeData() || !event->mimeData()->hasUrls())
    {
        return;
    }
    QStringList wavs;
    for (const QUrl &url : event->mimeData()->urls())
    {
        const QString p = url.toLocalFile();
        const QString suf = QFileInfo(p).suffix().toLower();
        if (suf == QStringLiteral("wav"))
        {
            wavs.append(p);
        }
        else if (suf == QStringLiteral("mem") || suf == QStringLiteral("bin"))
        {
            (void)importImageFile(p);
        }
        else if (suf == QStringLiteral("json"))
        {
            IsdProject loaded;
            QString err;
            if (Isd2360Image::loadProjectJson(p, loaded, &err))
            {
                m_project = loaded;
                m_projectPath = p;
                m_hasBuiltImage = false;
                refreshVpTable();
                refreshVmList();
                updateImageStats();
                appendLog(tr("Loaded project: %1").arg(p));
            }
        }
    }
    if (!wavs.isEmpty())
    {
        addWavFiles(wavs);
    }
}

void Isd2360Page::onDeviceStateChanged(DeviceState state, PinoutMode /*mode*/)
{
    m_deviceIdle = (state == DeviceState::Idle);
    updateActionStates();
}

void Isd2360Page::onOperationLockedChanged(bool locked)
{
    m_externalLocked = locked;
    updateActionStates();
}

void Isd2360Page::updateActionStates()
{
    const bool ready = m_deviceIdle && !m_externalLocked && !m_isdBusy;
    m_identifyBtn->setEnabled(ready);
    m_eraseBtn->setEnabled(ready);
    m_programBtn->setEnabled(ready);
    m_verifyBtn->setEnabled(ready);
    m_readbackBtn->setEnabled(ready);
    m_liveCard->setEnabled(ready);
    m_abortBtn->setEnabled(m_isdBusy);
}

void Isd2360Page::appendLog(const QString &line)
{
    const QString ts = QTime::currentTime().toString(QStringLiteral("HH:mm:ss"));
    m_logView->appendPlainText(QStringLiteral("[%1] %2").arg(ts, line));
    AppLog::instance().info(QStringLiteral("ISD2360"), line);
}

void Isd2360Page::onNewProjectClicked()
{
    m_project = Isd2360Image::createDefaultProject();
    m_projectPath.clear();
    m_hasBuiltImage = false;
    m_mpCfgEdit->setText(formatHexByte(m_project.mpCfg));
    m_pmpEdit->setText(QStringLiteral("0x%1").arg(m_project.pmp, 4, 16, QLatin1Char('0')).toUpper());
    refreshVpTable();
    refreshVmList();
    updateImageStats();
    appendLog(tr("Created new ISD2360 project"));
}

void Isd2360Page::onOpenProjectClicked()
{
    const QString path = QFileDialog::getOpenFileName(
        this, tr("Open ISD2360 Project"), AppConfig::instance().lastDir(QStringLiteral("isd2360")),
        tr("ISD2360 Project (*.isdproj.json *.json);;All Files (*)"));
    if (path.isEmpty())
    {
        return;
    }
    AppConfig::instance().setLastDirFromFile(QStringLiteral("isd2360"), path);
    IsdProject loaded;
    QString err;
    if (!Isd2360Image::loadProjectJson(path, loaded, &err))
    {
        QMessageBox::warning(this, tr("Open Failed"), err);
        return;
    }
    m_project = loaded;
    m_projectPath = path;
    m_hasBuiltImage = false;
    m_mpCfgEdit->setText(formatHexByte(m_project.mpCfg));
    m_pmpEdit->setText(QStringLiteral("0x%1").arg(m_project.pmp, 4, 16, QLatin1Char('0')).toUpper());
    refreshVpTable();
    refreshVmList();
    updateImageStats();
    appendLog(tr("Opened project: %1").arg(path));
}

void Isd2360Page::onSaveProjectClicked()
{
    m_project.mpCfg = parseHexByte(m_mpCfgEdit->text(), m_project.mpCfg);
    m_project.pmp = parseHexU16(m_pmpEdit->text(), m_project.pmp);
    QString path = m_projectPath;
    if (path.isEmpty())
    {
        const QString initDir = AppConfig::instance().lastDir(QStringLiteral("isd2360"));
        const QString defPath = initDir.isEmpty()
                                    ? QStringLiteral("voice_project.isdproj.json")
                                    : QDir(initDir).filePath(QStringLiteral("voice_project.isdproj.json"));
        path = QFileDialog::getSaveFileName(
            this, tr("Save ISD2360 Project"), defPath,
            tr("ISD2360 Project (*.isdproj.json *.json)"));
    }
    if (path.isEmpty())
    {
        return;
    }
    AppConfig::instance().setLastDirFromFile(QStringLiteral("isd2360"), path);
    QString err;
    if (!Isd2360Image::saveProjectJson(m_project, path, &err))
    {
        QMessageBox::warning(this, tr("Save Failed"), err);
        return;
    }
    m_projectPath = path;
    appendLog(tr("Saved project: %1").arg(path));
}

void Isd2360Page::onHidePageClicked()
{
    AppConfig::instance().setIsd2360Enabled(false);
}

bool Isd2360Page::addWavFiles(const QStringList &paths)
{
    int added = 0;
    for (const QString &p : paths)
    {
        WavAudio wav;
        QString err;
        if (!Isd2360Codec::loadWavFile(p, wav, &err))
        {
            appendLog(tr("Skipped %1: %2").arg(QFileInfo(p).fileName(), err));
            continue;
        }
        IsdVpItem vp;
        vp.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        vp.name = QFileInfo(p).completeBaseName();
        vp.sourceWavPath = p;
        vp.sourceSampleRate = wav.sampleRate;
        vp.rawPcm = wav.monoPcm;
        vp.targetSampleRate = Isd2360Codec::nearestSampleRate(wav.sampleRate);
        vp.compression = IsdCompression::E2Adpcm4;
        if (!Isd2360Image::encodeVpItem(vp, &err))
        {
            appendLog(tr("Encode failed %1: %2").arg(vp.name, err));
            continue;
        }
        m_project.vps.append(vp);
        ++added;
    }
    if (added > 0)
    {
        m_hasBuiltImage = false;
        refreshVpTable();
        refreshVmStepsTable();
        updateImageStats();
        appendLog(tr("Added %1 Voice Prompt(s)").arg(added));
    }
    return added > 0;
}

void Isd2360Page::onAddWavClicked()
{
    const QStringList files = QFileDialog::getOpenFileNames(
        this, tr("Select WAV Files"), AppConfig::instance().lastDir(QStringLiteral("isd2360")),
        tr("WAV Audio (*.wav *.WAV);;All Files (*)"));
    if (!files.isEmpty())
    {
        AppConfig::instance().setLastDirFromFile(QStringLiteral("isd2360"), files.first());
        addWavFiles(files);
    }
}

void Isd2360Page::onRemoveVpClicked()
{
    const int row = m_vpTable->currentRow();
    if (row < 0 || row >= m_project.vps.size())
    {
        return;
    }
    m_project.vps.removeAt(row);
    m_hasBuiltImage = false;
    refreshVpTable();
    refreshVmStepsTable();
    updateImageStats();
}

void Isd2360Page::onMoveVpUpClicked()
{
    const int row = m_vpTable->currentRow();
    if (row <= 0 || row >= m_project.vps.size())
    {
        return;
    }
    m_project.vps.swapItemsAt(row, row - 1);
    m_hasBuiltImage = false;
    refreshVpTable();
    m_vpTable->selectRow(row - 1);
    updateImageStats();
}

void Isd2360Page::onMoveVpDownClicked()
{
    const int row = m_vpTable->currentRow();
    if (row < 0 || row + 1 >= m_project.vps.size())
    {
        return;
    }
    m_project.vps.swapItemsAt(row, row + 1);
    m_hasBuiltImage = false;
    refreshVpTable();
    m_vpTable->selectRow(row + 1);
    updateImageStats();
}

void Isd2360Page::playWavBuffer(const QVector<int16_t> &pcm, uint32_t sampleRate)
{
    if (pcm.isEmpty() || sampleRate == 0)
    {
        return;
    }
    onStopAudioClicked();
    m_activePreviewWav = Isd2360Codec::saveWavBytes(pcm, sampleRate);
#ifdef Q_OS_WIN
    PlaySoundW(reinterpret_cast<LPCWSTR>(m_activePreviewWav.constData()), nullptr,
               SND_MEMORY | SND_ASYNC | SND_NODEFAULT);
#else
    auto *tmp = new QTemporaryFile(QStringLiteral("/tmp/cherrylink_isd_XXXXXX.wav"), this);
    if (tmp->open())
    {
        tmp->write(m_activePreviewWav);
        tmp->flush();
        const QString fname = tmp->fileName();
        tmp->setAutoRemove(false);
        tmp->deleteLater();
        auto *proc = new QProcess(this);
        connect(proc, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), proc,
                [proc, fname](int, QProcess::ExitStatus) {
                    QFile::remove(fname);
                    proc->deleteLater();
                });
        proc->start(QStringLiteral("aplay"), {fname});
    }
#endif
}

void Isd2360Page::onPreviewRawClicked()
{
    const int row = m_vpTable->currentRow();
    if (row < 0 || row >= m_project.vps.size())
    {
        return;
    }
    const IsdVpItem &vp = m_project.vps[row];
    if (vp.rawPcm.isEmpty())
    {
        appendLog(tr("Original PCM unavailable; playing decoded preview instead."));
        onPreviewDecodedClicked();
        return;
    }
    playWavBuffer(vp.rawPcm, vp.sourceSampleRate);
}

void Isd2360Page::onPreviewDecodedClicked()
{
    const int row = m_vpTable->currentRow();
    if (row < 0 || row >= m_project.vps.size())
    {
        return;
    }
    uint32_t sr = 8000;
    QString err;
    const QVector<int16_t> pcm = Isd2360Image::previewDecodedPcm(m_project.vps[row], &sr, &err);
    if (pcm.isEmpty())
    {
        appendLog(tr("Decode preview failed: %1").arg(err));
        return;
    }
    playWavBuffer(pcm, sr);
}

void Isd2360Page::onStopAudioClicked()
{
#ifdef Q_OS_WIN
    PlaySoundW(nullptr, nullptr, 0);
#endif
}

bool Isd2360Page::processVpItemAudio(int index,
                                     bool doTrim,
                                     bool doNormalize,
                                     double *gainDbOut,
                                     int *trimmedMsOut)
{
    if (index < 0 || index >= m_project.vps.size())
    {
        return false;
    }
    IsdVpItem &vp = m_project.vps[index];
    if (vp.rawPcm.isEmpty())
    {
        uint32_t decRate = 8000;
        const QVector<int16_t> decPcm = Isd2360Image::previewDecodedPcm(vp, &decRate, nullptr);
        if (decPcm.isEmpty())
        {
            return false;
        }
        vp.rawPcm = decPcm;
        vp.sourceSampleRate = decRate;
    }

    int trimmedSamples = 0;
    if (doTrim)
    {
        vp.rawPcm = Isd2360Codec::trimSilencePcm(
            vp.rawPcm, vp.sourceSampleRate, -40.0, 15, &trimmedSamples);
    }
    if (trimmedMsOut)
    {
        *trimmedMsOut = (vp.sourceSampleRate > 0)
                            ? static_cast<int>((static_cast<uint64_t>(trimmedSamples) * 1000ULL) /
                                               vp.sourceSampleRate)
                            : 0;
    }

    double gainDb = 0.0;
    if (doNormalize)
    {
        vp.rawPcm = Isd2360Codec::normalizePcm(vp.rawPcm, -6.0, &gainDb);
    }
    if (gainDbOut)
    {
        *gainDbOut = gainDb;
    }

    vp.durationSec =
        static_cast<double>(vp.rawPcm.size()) / static_cast<double>(qMax<uint32_t>(1U, vp.sourceSampleRate));
    QString err;
    if (!Isd2360Image::encodeVpItem(vp, &err))
    {
        appendLog(tr("Re-encode failed for %1: %2").arg(vp.name, err));
        return false;
    }
    return true;
}

void Isd2360Page::onNormalizeVpClicked()
{
    const int row = m_vpTable->currentRow();
    if (row < 0 || row >= m_project.vps.size())
    {
        appendLog(tr("Select a Voice Prompt row first."));
        return;
    }
    double gainDb = 0.0;
    if (!processVpItemAudio(row, false, true, &gainDb, nullptr))
    {
        return;
    }
    m_hasBuiltImage = false;
    refreshVpTable();
    m_vpTable->selectRow(row);
    updateImageStats();
    appendLog(tr("Normalized %1 to -6 dBFS (gain %2 dB).")
                  .arg(m_project.vps.at(row).name)
                  .arg(gainDb, 0, 'f', 1));
}

void Isd2360Page::onTrimSilenceVpClicked()
{
    const int row = m_vpTable->currentRow();
    if (row < 0 || row >= m_project.vps.size())
    {
        appendLog(tr("Select a Voice Prompt row first."));
        return;
    }
    int trimmedMs = 0;
    if (!processVpItemAudio(row, true, false, nullptr, &trimmedMs))
    {
        return;
    }
    m_hasBuiltImage = false;
    refreshVpTable();
    m_vpTable->selectRow(row);
    updateImageStats();
    appendLog(tr("Trimmed %1 ms silence on %2.")
                  .arg(trimmedMs)
                  .arg(m_project.vps.at(row).name));
}

void Isd2360Page::onBatchAudioProcess(bool doTrim, bool doNormalize)
{
    if (m_project.vps.isEmpty())
    {
        return;
    }
    const int prevRow = m_vpTable->currentRow();
    int okCount = 0;
    int totalTrimMs = 0;
    for (int i = 0; i < m_project.vps.size(); ++i)
    {
        int trimmedMs = 0;
        if (processVpItemAudio(i, doTrim, doNormalize, nullptr, &trimmedMs))
        {
            ++okCount;
            totalTrimMs += trimmedMs;
        }
    }
    m_hasBuiltImage = false;
    refreshVpTable();
    if (prevRow >= 0 && prevRow < m_vpTable->rowCount())
    {
        m_vpTable->selectRow(prevRow);
    }
    updateImageStats();
    appendLog(tr("Batch processed %1/%2 Voice Prompt(s) (trimmed %3 ms total).")
                  .arg(okCount)
                  .arg(m_project.vps.size())
                  .arg(totalTrimMs));
}

void Isd2360Page::refreshVpTable()
{
    m_updatingVpTable = true;
    const int prevRow = m_vpTable->currentRow();
    m_vpTable->setRowCount(m_project.vps.size());
    const int vmBase = m_project.vms.size();

    for (int i = 0; i < m_project.vps.size(); ++i)
    {
        const IsdVpItem &vp = m_project.vps[i];
        auto *idxItem = new QTableWidgetItem(QStringLiteral("%1 (#%2)").arg(i).arg(vmBase + i));
        idxItem->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled);
        auto *nameItem = new QTableWidgetItem(vp.name);
        nameItem->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled | Qt::ItemIsEditable);
        auto *srcRateItem =
            new QTableWidgetItem(QStringLiteral("%1 Hz").arg(vp.sourceSampleRate));
        srcRateItem->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled);

        auto *rateCombo = new QComboBox(m_vpTable);
        for (IsdSampleRate sr : Isd2360Codec::allSampleRates())
        {
            rateCombo->addItem(Isd2360Codec::sampleRateLabel(sr), static_cast<int>(sr));
        }
        const int srIdx = rateCombo->findData(static_cast<int>(vp.targetSampleRate));
        if (srIdx >= 0)
        {
            rateCombo->setCurrentIndex(srIdx);
        }

        auto *compCombo = new QComboBox(m_vpTable);
        for (IsdCompression c : Isd2360Codec::allCompressions())
        {
            compCombo->addItem(Isd2360Codec::compressionName(c), static_cast<int>(c));
        }
        const int compIdx = compCombo->findData(static_cast<int>(vp.compression));
        if (compIdx >= 0)
        {
            compCombo->setCurrentIndex(compIdx);
        }

        auto *sizeItem =
            new QTableWidgetItem(QStringLiteral("%1 B").arg(vp.encodedBytes.size()));
        sizeItem->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled);
        auto *durItem =
            new QTableWidgetItem(QString::number(vp.durationSec, 'f', 2) + QStringLiteral(" s"));
        durItem->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled);

        m_vpTable->setItem(i, 0, idxItem);
        m_vpTable->setItem(i, 1, nameItem);
        m_vpTable->setItem(i, 2, srcRateItem);
        m_vpTable->setCellWidget(i, 3, rateCombo);
        m_vpTable->setCellWidget(i, 4, compCombo);
        m_vpTable->setItem(i, 5, sizeItem);
        m_vpTable->setItem(i, 6, durItem);

        connect(rateCombo, qOverload<int>(&QComboBox::currentIndexChanged), this,
                [this, i, rateCombo](int) {
                    if (i < m_project.vps.size())
                    {
                        m_project.vps[i].targetSampleRate =
                            static_cast<IsdSampleRate>(rateCombo->currentData().toInt());
                        QString err;
                        (void)Isd2360Image::encodeVpItem(m_project.vps[i], &err);
                        m_hasBuiltImage = false;
                        m_vpTable->item(i, 5)->setText(
                            QStringLiteral("%1 B").arg(m_project.vps[i].encodedBytes.size()));
                        updateImageStats();
                    }
                });
        connect(compCombo, qOverload<int>(&QComboBox::currentIndexChanged), this,
                [this, i, compCombo](int) {
                    if (i < m_project.vps.size())
                    {
                        m_project.vps[i].compression =
                            static_cast<IsdCompression>(compCombo->currentData().toInt());
                        QString err;
                        (void)Isd2360Image::encodeVpItem(m_project.vps[i], &err);
                        m_hasBuiltImage = false;
                        m_vpTable->item(i, 5)->setText(
                            QStringLiteral("%1 B").arg(m_project.vps[i].encodedBytes.size()));
                        updateImageStats();
                    }
                });
    }

    if (prevRow >= 0 && prevRow < m_vpTable->rowCount())
    {
        m_vpTable->selectRow(prevRow);
    }
    else if (m_vpTable->rowCount() > 0)
    {
        m_vpTable->selectRow(0);
    }
    m_updatingVpTable = false;
}

void Isd2360Page::refreshVmList()
{
    const int cur = m_vmList->currentRow();
    m_vmList->clear();
    for (int i = 0; i < m_project.vms.size(); ++i)
    {
        const IsdVmItem &vm = m_project.vms[i];
        m_vmList->addItem(QStringLiteral("%1: %2%3")
                              .arg(i)
                              .arg(vm.name)
                              .arg(vm.isSystem ? tr(" [SYS]") : QString()));
    }
    if (cur >= 0 && cur < m_vmList->count())
    {
        m_vmList->setCurrentRow(cur);
    }
    else if (m_vmList->count() > 0)
    {
        m_vmList->setCurrentRow(0);
    }
    refreshVmStepsTable();
}

void Isd2360Page::onAddVmClicked()
{
    IsdVmItem vm;
    vm.name = QStringLiteral("VM_%1").arg(m_project.vms.size());
    vm.isSystem = false;
    m_project.vms.append(vm);
    m_hasBuiltImage = false;
    refreshVmList();
    m_vmList->setCurrentRow(m_project.vms.size() - 1);
    refreshVpTable();
    updateImageStats();
}

void Isd2360Page::onRemoveVmClicked()
{
    const int row = m_vmList->currentRow();
    if (row < 3 || row >= m_project.vms.size())
    {
        return; // System VMs 0..2 cannot be removed
    }
    m_project.vms.removeAt(row);
    m_hasBuiltImage = false;
    refreshVmList();
    refreshVpTable();
    updateImageStats();
}

void Isd2360Page::onVmSelectionChanged()
{
    const int row = m_vmList->currentRow();
    m_removeVmBtn->setEnabled(row >= 3 && row < m_project.vms.size());
    refreshVmStepsTable();
}

void Isd2360Page::onAddVmStepClicked()
{
    const int vmIdx = m_vmList->currentRow();
    if (vmIdx < 0 || vmIdx >= m_project.vms.size())
    {
        return;
    }
    IsdVmStep st;
    st.type = m_project.vps.isEmpty() ? IsdVmOpType::CfgWrite : IsdVmOpType::PlayVp;
    st.vpIndex = 0;
    m_project.vms[vmIdx].steps.append(st);
    m_hasBuiltImage = false;
    refreshVmStepsTable();
    updateImageStats();
}

void Isd2360Page::onRemoveVmStepClicked()
{
    const int vmIdx = m_vmList->currentRow();
    const int stepIdx = m_stepTable->currentRow();
    if (vmIdx < 0 || vmIdx >= m_project.vms.size() || stepIdx < 0 ||
        stepIdx >= m_project.vms[vmIdx].steps.size())
    {
        return;
    }
    m_project.vms[vmIdx].steps.removeAt(stepIdx);
    m_hasBuiltImage = false;
    refreshVmStepsTable();
    updateImageStats();
}

void Isd2360Page::onMoveVmStepUpClicked()
{
    const int vmIdx = m_vmList->currentRow();
    const int stepIdx = m_stepTable->currentRow();
    if (vmIdx < 0 || vmIdx >= m_project.vms.size() || stepIdx <= 0 ||
        stepIdx >= m_project.vms[vmIdx].steps.size())
    {
        return;
    }
    m_project.vms[vmIdx].steps.swapItemsAt(stepIdx, stepIdx - 1);
    m_hasBuiltImage = false;
    refreshVmStepsTable();
    m_stepTable->selectRow(stepIdx - 1);
    updateImageStats();
}

void Isd2360Page::onMoveVmStepDownClicked()
{
    const int vmIdx = m_vmList->currentRow();
    const int stepIdx = m_stepTable->currentRow();
    if (vmIdx < 0 || vmIdx >= m_project.vms.size() || stepIdx < 0 ||
        stepIdx + 1 >= m_project.vms[vmIdx].steps.size())
    {
        return;
    }
    m_project.vms[vmIdx].steps.swapItemsAt(stepIdx, stepIdx + 1);
    m_hasBuiltImage = false;
    refreshVmStepsTable();
    m_stepTable->selectRow(stepIdx + 1);
    updateImageStats();
}

void Isd2360Page::refreshVmStepsTable()
{
    const int vmIdx = m_vmList->currentRow();
    if (vmIdx < 0 || vmIdx >= m_project.vms.size())
    {
        m_stepTable->setRowCount(0);
        m_vmHexEdit->clear();
        return;
    }

    auto &steps = m_project.vms[vmIdx].steps;
    m_stepTable->setRowCount(steps.size());

    for (int s = 0; s < steps.size(); ++s)
    {
        const IsdVmStep &st = steps[s];
        auto *numItem = new QTableWidgetItem(QString::number(s));
        numItem->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled);
        m_stepTable->setItem(s, 0, numItem);

        auto *opCombo = new QComboBox(m_stepTable);
        opCombo->addItem(tr("CFG (WR_CFG_REG)"), static_cast<int>(IsdVmOpType::CfgWrite));
        opCombo->addItem(tr("PLAY_VP"), static_cast<int>(IsdVmOpType::PlayVp));
        opCombo->addItem(tr("LOOP_VP"), static_cast<int>(IsdVmOpType::LoopVp));
        opCombo->addItem(tr("WAIT_CNTR_INT"), static_cast<int>(IsdVmOpType::WaitCntrInt));
        opCombo->addItem(tr("EXE_VM"), static_cast<int>(IsdVmOpType::ExeVm));
        opCombo->addItem(tr("PD (Power Down)"), static_cast<int>(IsdVmOpType::PowerDown));
        opCombo->addItem(tr("Finish (0xFF)"), static_cast<int>(IsdVmOpType::Finish));
        opCombo->addItem(tr("RawHex"), static_cast<int>(IsdVmOpType::RawHex));
        opCombo->setCurrentIndex(opCombo->findData(static_cast<int>(st.type)));
        m_stepTable->setCellWidget(s, 1, opCombo);

        if (st.type == IsdVmOpType::CfgWrite)
        {
            auto *regCombo = new QComboBox(m_stepTable);
            regCombo->setEditable(true);
            regCombo->setMinimumContentsLength(16);
            regCombo->setSizeAdjustPolicy(QComboBox::AdjustToContents);
            populateRegAddrCombo(regCombo);
            const int found = regCombo->findData(st.regAddr);
            if (found >= 0)
            {
                regCombo->setCurrentIndex(found);
            }
            else
            {
                regCombo->setEditText(QStringLiteral("%1 (CFG%2)").arg(
                    formatHexByte(st.regAddr),
                    QStringLiteral("%1").arg(st.regAddr, 2, 16, QLatin1Char('0')).toUpper()));
            }

            auto *valEdit = new QLineEdit(formatHexByte(st.regVal), m_stepTable);
            m_stepTable->setCellWidget(s, 2, regCombo);
            m_stepTable->setCellWidget(s, 3, valEdit);

            connect(regCombo, &QComboBox::currentTextChanged, this,
                    [this, vmIdx, s, regCombo](const QString &) {
                        if (vmIdx < m_project.vms.size() && s < m_project.vms[vmIdx].steps.size())
                        {
                            m_project.vms[vmIdx].steps[s].regAddr =
                                parseRegAddrCombo(regCombo, m_project.vms[vmIdx].steps[s].regAddr);
                            m_hasBuiltImage = false;
                            updateVmCompiledPreview();
                            updateImageStats();
                        }
                    });
            if (QLineEdit *stepRegEdit = regCombo->lineEdit())
            {
                connect(stepRegEdit, &QLineEdit::editingFinished, this,
                        [this, vmIdx, s, regCombo]() {
                            syncRegAddrComboText(regCombo);
                            if (vmIdx < m_project.vms.size() &&
                                s < m_project.vms[vmIdx].steps.size())
                            {
                                m_project.vms[vmIdx].steps[s].regAddr = parseRegAddrCombo(
                                    regCombo, m_project.vms[vmIdx].steps[s].regAddr);
                                m_hasBuiltImage = false;
                                updateVmCompiledPreview();
                                updateImageStats();
                            }
                        });
            }
            connect(valEdit, &QLineEdit::editingFinished, this, [this, vmIdx, s, valEdit]() {
                if (vmIdx < m_project.vms.size() && s < m_project.vms[vmIdx].steps.size())
                {
                    m_project.vms[vmIdx].steps[s].regVal = parseHexByte(valEdit->text(), 0);
                    m_hasBuiltImage = false;
                    updateVmCompiledPreview();
                    updateImageStats();
                }
            });
        }
        else if (st.type == IsdVmOpType::PlayVp || st.type == IsdVmOpType::LoopVp)
        {
            auto *vpCombo = new QComboBox(m_stepTable);
            for (int v = 0; v < m_project.vps.size(); ++v)
            {
                vpCombo->addItem(QStringLiteral("%1: %2").arg(v).arg(m_project.vps[v].name), v);
            }
            if (vpCombo->count() == 0)
            {
                vpCombo->addItem(tr("(No VP)"), 0);
            }
            const int vFound = vpCombo->findData(st.vpIndex);
            if (vFound >= 0)
            {
                vpCombo->setCurrentIndex(vFound);
            }
            m_stepTable->setCellWidget(s, 2, vpCombo);
            connect(vpCombo, qOverload<int>(&QComboBox::currentIndexChanged), this,
                    [this, vmIdx, s, vpCombo](int) {
                        if (vmIdx < m_project.vms.size() && s < m_project.vms[vmIdx].steps.size())
                        {
                            m_project.vms[vmIdx].steps[s].vpIndex = vpCombo->currentData().toInt();
                            m_hasBuiltImage = false;
                            updateVmCompiledPreview();
                            updateImageStats();
                        }
                    });

            if (st.type == IsdVmOpType::LoopVp)
            {
                auto *cntSpin = new QSpinBox(m_stepTable);
                cntSpin->setRange(1, 65535);
                cntSpin->setValue(st.loopCount);
                m_stepTable->setCellWidget(s, 3, cntSpin);
                connect(cntSpin, qOverload<int>(&QSpinBox::valueChanged), this,
                        [this, vmIdx, s](int val) {
                            if (vmIdx < m_project.vms.size() &&
                                s < m_project.vms[vmIdx].steps.size())
                            {
                                m_project.vms[vmIdx].steps[s].loopCount =
                                    static_cast<uint16_t>(val);
                                m_hasBuiltImage = false;
                                updateVmCompiledPreview();
                                updateImageStats();
                            }
                        });
            }
            else
            {
                m_stepTable->setItem(s, 3, new QTableWidgetItem(QStringLiteral("-")));
            }
        }
        else if (st.type == IsdVmOpType::ExeVm)
        {
            auto *vmCombo = new QComboBox(m_stepTable);
            for (int v = 0; v < m_project.vms.size(); ++v)
            {
                vmCombo->addItem(QStringLiteral("%1: %2").arg(v).arg(m_project.vms[v].name), v);
            }
            const int mFound = vmCombo->findData(st.vmIndex);
            if (mFound >= 0)
            {
                vmCombo->setCurrentIndex(mFound);
            }
            m_stepTable->setCellWidget(s, 2, vmCombo);
            m_stepTable->setItem(s, 3, new QTableWidgetItem(QStringLiteral("-")));
            connect(vmCombo, qOverload<int>(&QComboBox::currentIndexChanged), this,
                    [this, vmIdx, s, vmCombo](int) {
                        if (vmIdx < m_project.vms.size() && s < m_project.vms[vmIdx].steps.size())
                        {
                            m_project.vms[vmIdx].steps[s].vmIndex = vmCombo->currentData().toInt();
                            m_hasBuiltImage = false;
                            updateVmCompiledPreview();
                            updateImageStats();
                        }
                    });
        }
        else if (st.type == IsdVmOpType::RawHex)
        {
            auto *hexEdit = new QLineEdit(st.rawHex, m_stepTable);
            hexEdit->setPlaceholderText(tr("e.g. B8 08 02 03"));
            m_stepTable->setCellWidget(s, 2, hexEdit);
            m_stepTable->setItem(s, 3, new QTableWidgetItem(QStringLiteral("Hex")));
            connect(hexEdit, &QLineEdit::editingFinished, this, [this, vmIdx, s, hexEdit]() {
                if (vmIdx < m_project.vms.size() && s < m_project.vms[vmIdx].steps.size())
                {
                    m_project.vms[vmIdx].steps[s].rawHex = hexEdit->text();
                    m_hasBuiltImage = false;
                    updateVmCompiledPreview();
                    updateImageStats();
                }
            });
        }
        else
        {
            m_stepTable->setItem(s, 2, new QTableWidgetItem(QStringLiteral("-")));
            m_stepTable->setItem(s, 3, new QTableWidgetItem(QStringLiteral("-")));
        }

        connect(opCombo, qOverload<int>(&QComboBox::currentIndexChanged), this,
                [this, vmIdx, s, opCombo](int) {
                    if (vmIdx < m_project.vms.size() && s < m_project.vms[vmIdx].steps.size())
                    {
                        m_project.vms[vmIdx].steps[s].type =
                            static_cast<IsdVmOpType>(opCombo->currentData().toInt());
                        m_hasBuiltImage = false;
                        refreshVmStepsTable();
                        updateImageStats();
                    }
                });
    }

    updateVmCompiledPreview();
}

void Isd2360Page::updateVmCompiledPreview()
{
    const int vmIdx = m_vmList->currentRow();
    if (vmIdx < 0 || vmIdx >= m_project.vms.size())
    {
        m_vmHexEdit->clear();
        return;
    }
    QByteArray compiled;
    QString err;
    if (Isd2360Image::compileVmSteps(m_project.vms[vmIdx].steps, m_project.vms.size(), compiled,
                                     &err))
    {
        m_vmHexEdit->setText(QString::fromLatin1(compiled.toHex(' ').toUpper()));
    }
    else
    {
        m_vmHexEdit->setText(err);
    }
}

void Isd2360Page::updateImageStats()
{
    m_project.mpCfg = parseHexByte(m_mpCfgEdit->text(), m_project.mpCfg);
    m_project.pmp = parseHexU16(m_pmpEdit->text(), m_project.pmp);

    IsdBuiltImage tmp;
    QString err;
    const uint32_t cap = qMax<uint32_t>(4096U, m_project.flashCapacityBytes);
    if (Isd2360Image::buildImage(m_project, tmp, &err))
    {
        const int pct = qBound(0, static_cast<int>((tmp.binary.size() * 100LL) / cap), 100);
        m_capBar->setRange(0, 100);
        m_capBar->setValue(pct);
        m_capUsageLabel->setText(tr("Used: %1 B (%2 x 4KB blocks) / %3 KB")
                                     .arg(tmp.usedBytes)
                                     .arg(tmp.num4KbBlocks)
                                     .arg(cap / 1024U));
    }
    else
    {
        m_capBar->setValue(0);
        m_capUsageLabel->setText(err);
    }
}

bool Isd2360Page::ensureBuiltImage(bool rebuildAlways)
{
    if (!rebuildAlways && m_hasBuiltImage && !m_builtImage.binary.isEmpty())
    {
        return true;
    }
    m_project.mpCfg = parseHexByte(m_mpCfgEdit->text(), m_project.mpCfg);
    m_project.pmp = parseHexU16(m_pmpEdit->text(), m_project.pmp);

    QString err;
    if (!Isd2360Image::buildImage(m_project, m_builtImage, &err))
    {
        QMessageBox::warning(this, tr("Build Failed"), err);
        appendLog(tr("Build failed: %1").arg(err));
        return false;
    }
    m_hasBuiltImage = true;
    updateImageStats();
    return true;
}

void Isd2360Page::onBuildImageClicked()
{
    if (ensureBuiltImage(true))
    {
        appendLog(tr("Built ISD2360 image: %1 bytes (%2 sectors, %3 VPs, %4 VMs)")
                      .arg(m_builtImage.binary.size())
                      .arg(m_builtImage.num4KbBlocks)
                      .arg(m_project.vps.size())
                      .arg(m_project.vms.size()));
    }
}

bool Isd2360Page::importImageFile(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
    {
        QMessageBox::warning(this, tr("Import Failed"), tr("Cannot open %1").arg(path));
        return false;
    }
    const QByteArray raw = f.readAll();
    IsdProject parsed;
    QString err;
    if (!Isd2360Image::parseImage(raw, parsed, &err))
    {
        QMessageBox::warning(this, tr("Import Failed"), err);
        return false;
    }
    parsed.flashCapacityBytes = m_project.flashCapacityBytes;
    m_project = parsed;
    m_builtImage.binary = raw;
    m_builtImage.num4KbBlocks = static_cast<uint16_t>((raw.size() + 4095) / 4096);
    m_builtImage.usedBytes = static_cast<uint32_t>(raw.size());
    m_hasBuiltImage = true;
    m_mpCfgEdit->setText(formatHexByte(m_project.mpCfg));
    m_pmpEdit->setText(QStringLiteral("0x%1").arg(m_project.pmp, 4, 16, QLatin1Char('0')).toUpper());
    refreshVpTable();
    refreshVmList();
    updateImageStats();
    appendLog(tr("Imported image %1 (%2 bytes, %3 VPs)")
                  .arg(QFileInfo(path).fileName())
                  .arg(raw.size())
                  .arg(m_project.vps.size()));
    return true;
}

void Isd2360Page::onImportMemClicked()
{
    const QString path = QFileDialog::getOpenFileName(
        this, tr("Import ISD2360 Image"), AppConfig::instance().lastDir(QStringLiteral("isd2360")),
        tr("ISD2360 Images (*.mem *.bin);;All Files (*)"));
    if (!path.isEmpty())
    {
        AppConfig::instance().setLastDirFromFile(QStringLiteral("isd2360"), path);
        (void)importImageFile(path);
    }
}

void Isd2360Page::onExportMemClicked()
{
    if (!ensureBuiltImage(true))
    {
        return;
    }
    const QString initDir = AppConfig::instance().lastDir(QStringLiteral("isd2360"));
    const QString defPath = initDir.isEmpty() ? QStringLiteral("isd2360_image.mem")
                                              : QDir(initDir).filePath(QStringLiteral("isd2360_image.mem"));
    const QString path = QFileDialog::getSaveFileName(
        this, tr("Export .mem Image"), defPath,
        tr("ISD2360 Memory File (*.mem);;All Files (*)"));
    if (path.isEmpty())
    {
        return;
    }
    AppConfig::instance().setLastDirFromFile(QStringLiteral("isd2360"), path);
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
    {
        QMessageBox::warning(this, tr("Export Failed"), f.errorString());
        return;
    }
    f.write(m_builtImage.binary);
    appendLog(tr("Exported .mem: %1 (%2 bytes)").arg(path).arg(m_builtImage.binary.size()));
}

void Isd2360Page::onExportBinClicked()
{
    if (!ensureBuiltImage(true))
    {
        return;
    }
    const QString initDir = AppConfig::instance().lastDir(QStringLiteral("isd2360"));
    const QString defPath = initDir.isEmpty() ? QStringLiteral("isd2360_image.bin")
                                              : QDir(initDir).filePath(QStringLiteral("isd2360_image.bin"));
    const QString path = QFileDialog::getSaveFileName(
        this, tr("Export .bin Image"), defPath,
        tr("Binary Image (*.bin);;All Files (*)"));
    if (path.isEmpty())
    {
        return;
    }
    AppConfig::instance().setLastDirFromFile(QStringLiteral("isd2360"), path);
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
    {
        QMessageBox::warning(this, tr("Export Failed"), f.errorString());
        return;
    }
    f.write(m_builtImage.binary);
    appendLog(tr("Exported .bin: %1 (%2 bytes)").arg(path).arg(m_builtImage.binary.size()));
}

void Isd2360Page::onExportHeaderClicked()
{
    const QString initDir = AppConfig::instance().lastDir(QStringLiteral("isd2360"));
    const QString defPath = initDir.isEmpty()
                                ? QStringLiteral("isd2360_voice_table.h")
                                : QDir(initDir).filePath(QStringLiteral("isd2360_voice_table.h"));
    const QString path = QFileDialog::getSaveFileName(
        this, tr("Export C Header"), defPath,
        tr("C Header (*.h);;All Files (*)"));
    if (path.isEmpty())
    {
        return;
    }
    AppConfig::instance().setLastDirFromFile(QStringLiteral("isd2360"), path);
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
    {
        QMessageBox::warning(this, tr("Export Failed"), f.errorString());
        return;
    }
    f.write(Isd2360Image::exportCHeader(m_project).toUtf8());
    appendLog(tr("Exported C header: %1").arg(path));
}

IsdProgOptions Isd2360Page::collectProgOptions() const
{
    IsdProgOptions opts;
    opts.spiClockHz = m_spiClkCombo->currentData().toUInt();
    opts.useHardwareRdy = m_flowModeCombo->currentData().toBool();
    opts.byteDelayUs = static_cast<uint16_t>(m_byteDelaySpin->value());
    opts.addrDelayUs = 2U;
    opts.rdyTimeoutMs = 100U;
    opts.checkMisoInt = true;
    opts.chipEraseBeforeWrite = m_eraseBeforeWriteChk->isChecked();
    opts.verifyAfterWrite = m_verifyAfterWriteChk->isChecked();
    return opts;
}

void Isd2360Page::onIdentifyClicked()
{
    m_isdBusy = true;
    updateActionStates();
    DeviceManager::instance().runIsdIdentify(collectProgOptions());
}

void Isd2360Page::onEraseClicked()
{
    m_isdBusy = true;
    updateActionStates();
    DeviceManager::instance().runIsdErase(collectProgOptions(), true);
}

void Isd2360Page::onProgramClicked()
{
    if (!ensureBuiltImage(true))
    {
        return;
    }
    m_isdBusy = true;
    updateActionStates();
    DeviceManager::instance().runIsdWrite(collectProgOptions(), 0U, m_builtImage.binary);
}

void Isd2360Page::onVerifyClicked()
{
    if (!ensureBuiltImage(true))
    {
        return;
    }
    m_isdBusy = true;
    updateActionStates();
    DeviceManager::instance().runIsdVerify(collectProgOptions(), 0U, m_builtImage.binary);
}

void Isd2360Page::onReadbackClicked()
{
    m_isdBusy = true;
    updateActionStates();
    const uint32_t readLen = qMax<uint32_t>(4096U, m_project.flashCapacityBytes);
    DeviceManager::instance().runIsdRead(collectProgOptions(), 0U, readLen);
}

void Isd2360Page::onAbortClicked()
{
    DeviceManager::instance().requestAbortIsdOperation();
    appendLog(tr("Abort requested..."));
}

void Isd2360Page::onCtrlActionClicked(IsdControlAction action)
{
    m_isdBusy = true;
    updateActionStates();
    DeviceManager::instance().runIsdControl(
        collectProgOptions(), action, static_cast<quint16>(m_liveIdxSpin->value()));
}

void Isd2360Page::onReadCfgClicked()
{
    const uint8_t regAddr = parseRegAddrCombo(m_regAddrCombo, 0U);
    m_isdBusy = true;
    updateActionStates();
    DeviceManager::instance().runIsdControl(
        collectProgOptions(), IsdControlAction::ReadCfgReg, 1U, regAddr);
}

void Isd2360Page::onWriteCfgClicked()
{
    const uint8_t regAddr = parseRegAddrCombo(m_regAddrCombo, 0U);
    const uint8_t regVal = parseHexByte(m_regValEdit->text(), 0);
    QByteArray payload(1, static_cast<char>(regVal));
    m_isdBusy = true;
    updateActionStates();
    DeviceManager::instance().runIsdControl(
        collectProgOptions(), IsdControlAction::WriteCfgReg, 1U, regAddr, payload);
}

void Isd2360Page::onIsdProgress(quint32 done, quint32 total, const QString &stage)
{
    const int pct = (total > 0) ? qBound(0, static_cast<int>((done * 100ULL) / total), 100) : 0;
    m_progBar->setValue(pct);
    m_progStageLabel->setText(stage);
}

void Isd2360Page::onIsdIdentifyFinished(bool ok, const ProgrammerProtocol::IsdChipId &id,
                                        const QString &message)
{
    m_isdBusy = false;
    updateActionStates();
    if (ok)
    {
        m_chipIdentified = true;
        m_chipIdLabel->setText(message);
        const int idx = m_capCombo->findData(id.flashSizeBytes);
        if (idx >= 0)
        {
            m_capCombo->setCurrentIndex(idx);
        }
    }
    appendLog(message);
}

void Isd2360Page::onIsdEraseFinished(bool ok, const QString &message)
{
    m_isdBusy = false;
    updateActionStates();
    m_progStageLabel->setText(message);
    if (!ok)
    {
        QMessageBox::warning(this, tr("Erase Failed"), message);
    }
    appendLog(message);
}

void Isd2360Page::onIsdWriteFinished(bool ok, quint32 /*crc32*/, const QString &message)
{
    m_isdBusy = false;
    updateActionStates();
    m_progStageLabel->setText(message);
    if (!ok)
    {
        QMessageBox::warning(this, tr("Program Failed"), message);
    }
    appendLog(message);
}

void Isd2360Page::onIsdReadFinished(bool ok, const QByteArray &data, quint32 /*crc32*/,
                                    const QString &message)
{
    m_isdBusy = false;
    updateActionStates();
    m_progStageLabel->setText(message);
    appendLog(message);
    if (!ok)
    {
        QMessageBox::warning(this, tr("Readback Failed"), message);
        return;
    }

    const QString initDir = AppConfig::instance().lastDir(QStringLiteral("isd2360"));
    const QString defSave = initDir.isEmpty()
                                ? QStringLiteral("isd2360_readback.bin")
                                : QDir(initDir).filePath(QStringLiteral("isd2360_readback.bin"));
    const QString savePath = QFileDialog::getSaveFileName(
        this, tr("Save Readback Image"), defSave,
        tr("Binary / MEM (*.bin *.mem);;All Files (*)"));
    if (!savePath.isEmpty())
    {
        AppConfig::instance().setLastDirFromFile(QStringLiteral("isd2360"), savePath);
        QFile f(savePath);
        if (f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        {
            f.write(data);
            appendLog(tr("Saved readback: %1 (%2 bytes)").arg(savePath).arg(data.size()));
        }
    }

    IsdProject parsed;
    if (Isd2360Image::parseImage(data, parsed, nullptr))
    {
        appendLog(tr("Readback image parsed: %1 VPs, %2 VMs")
                      .arg(parsed.vps.size())
                      .arg(parsed.vms.size()));
    }
}

void Isd2360Page::onIsdVerifyFinished(bool ok, quint32 /*hostCrc*/, quint32 /*chipCrc*/,
                                      const QString &message)
{
    m_isdBusy = false;
    updateActionStates();
    m_progStageLabel->setText(message);
    if (!ok)
    {
        QMessageBox::warning(this, tr("Verify Failed"), message);
    }
    appendLog(message);
}

void Isd2360Page::onIsdControlFinished(bool ok, const QString &summary, const QByteArray &rxData)
{
    m_isdBusy = false;
    updateActionStates();
    m_progStageLabel->setText(summary);
    if (ok && !rxData.isEmpty() && rxData.size() == 1)
    {
        m_regValEdit->setText(formatHexByte(static_cast<uint8_t>(rxData[0])));
    }
    appendLog(summary);
}

} // namespace CherryLink
