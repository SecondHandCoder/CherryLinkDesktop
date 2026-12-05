#include "modules/flash/FlashPage.h"

#include "app/ThemeManager.h"
#include "core/AppLog.h"
#include "core/DeviceManager.h"
#include "core/HardwareTypes.h"
#include "modules/flash/HexEditorWidget.h"
#include "widgets/PinoutDiagramWidget.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDragEnterEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QMimeData>
#include <QProgressBar>
#include <QPushButton>
#include <QStyle>
#include <QUrl>
#include <QVBoxLayout>

namespace CherryLink
{
namespace
{
constexpr uint32_t kDefaultBufferFallbackSize = 4096U;

QString firstDroppedFile(const QMimeData *mime)
{
    if (!mime || !mime->hasUrls())
    {
        return QString();
    }
    const QList<QUrl> urls = mime->urls();
    for (const QUrl &url : urls)
    {
        if (url.isLocalFile())
        {
            const QString local = url.toLocalFile();
            if (QFileInfo(local).isFile())
            {
                return local;
            }
        }
    }
    return QString();
}
} // namespace

FlashPage::FlashPage(QWidget *parent)
    : QWidget(parent)
    , m_doc(std::make_unique<HexDocument>())
{
    QString dbErr;
    if (!m_db.loadDefault(&dbErr))
    {
        AppLog::instance().warning(QStringLiteral("Flash"), dbErr);
    }

    auto *outerLayout = new QHBoxLayout(this);
    outerLayout->setContentsMargins(16, 14, 16, 12);
    outerLayout->setSpacing(14);

    auto *leftCol = new QVBoxLayout();
    leftCol->setContentsMargins(0, 0, 0, 0);
    leftCol->setSpacing(10);

    m_titleLabel = new QLabel(this);
    m_titleLabel->setObjectName(QStringLiteral("PageTitle"));
    m_subtitleLabel = new QLabel(this);
    m_subtitleLabel->setObjectName(QStringLiteral("PageSubtitle"));
    leftCol->addWidget(m_titleLabel);
    leftCol->addWidget(m_subtitleLabel);

    // 1. Bus & chip selection group (2 compact rows: bus/clock/probe + vendor/filter/model)
    m_chipGroup = new QGroupBox(this);
    auto *chipGroupLayout = new QVBoxLayout(m_chipGroup);
    chipGroupLayout->setSpacing(6);

    auto *busRow = new QHBoxLayout();
    busRow->setSpacing(8);
    m_busLabel = new QLabel(m_chipGroup);
    m_busCombo = new QComboBox(m_chipGroup);
    m_busCombo->addItem(QString(), static_cast<int>(PinoutMode::Spi));
    m_busCombo->addItem(QString(), static_cast<int>(PinoutMode::I2c));

    m_clockLabel = new QLabel(m_chipGroup);
    m_clockCombo = new QComboBox(m_chipGroup);

    m_jedecBtn = new QPushButton(m_chipGroup);
    m_jedecBtn->setProperty("variant", QStringLiteral("primary"));

    busRow->addWidget(m_busLabel);
    busRow->addWidget(m_busCombo);
    busRow->addWidget(m_clockLabel);
    busRow->addWidget(m_clockCombo);
    busRow->addStretch(1);
    busRow->addWidget(m_jedecBtn);
    chipGroupLayout->addLayout(busRow);

    auto *chipRow = new QHBoxLayout();
    chipRow->setSpacing(8);
    m_vendorLabel = new QLabel(m_chipGroup);
    m_vendorCombo = new QComboBox(m_chipGroup);
    m_vendorCombo->setMinimumWidth(125);

    m_chipFilterEdit = new QLineEdit(m_chipGroup);
    m_chipFilterEdit->setClearButtonEnabled(true);
    m_chipFilterEdit->setMaximumWidth(175);

    m_modelLabel = new QLabel(m_chipGroup);
    m_modelCombo = new QComboBox(m_chipGroup);
    m_modelCombo->setMinimumWidth(185);

    chipRow->addWidget(m_vendorLabel);
    chipRow->addWidget(m_vendorCombo);
    chipRow->addWidget(m_chipFilterEdit);
    chipRow->addWidget(m_modelLabel);
    chipRow->addWidget(m_modelCombo, 1);
    chipGroupLayout->addLayout(chipRow);
    leftCol->addWidget(m_chipGroup);

    // 2. I2C pull-up hardware notice banner + 24xx range controls
    m_i2cBanner = new QFrame(this);
    m_i2cBanner->setObjectName(QStringLiteral("NoticeBanner"));
    auto *bannerLayout = new QHBoxLayout(m_i2cBanner);
    bannerLayout->setContentsMargins(12, 6, 12, 6);
    m_i2cBannerText = new QLabel(m_i2cBanner);
    m_i2cBannerText->setObjectName(QStringLiteral("NoticeBannerText"));
    m_i2cBannerText->setWordWrap(true);
    bannerLayout->addWidget(m_i2cBannerText);
    leftCol->addWidget(m_i2cBanner);

    m_i2cRangeBar = new QFrame(this);
    m_i2cRangeBar->setObjectName(QStringLiteral("CardPanel"));
    auto *i2cRangeLayout = new QHBoxLayout(m_i2cRangeBar);
    i2cRangeLayout->setContentsMargins(12, 6, 12, 6);
    i2cRangeLayout->setSpacing(8);

    m_i2cFullRangeCheck = new QCheckBox(m_i2cRangeBar);
    m_i2cFullRangeCheck->setChecked(true);
    m_i2cStartAddrLabel = new QLabel(m_i2cRangeBar);
    m_i2cStartAddrEdit = new QLineEdit(QStringLiteral("0x0000"), m_i2cRangeBar);
    m_i2cStartAddrEdit->setMaximumWidth(92);
    m_i2cLengthLabel = new QLabel(m_i2cRangeBar);
    m_i2cLengthEdit = new QLineEdit(QStringLiteral("256"), m_i2cRangeBar);
    m_i2cLengthEdit->setMaximumWidth(92);
    m_i2cReadAllBtn = new QPushButton(m_i2cRangeBar);
    m_i2cWriteAllBtn = new QPushButton(m_i2cRangeBar);

    i2cRangeLayout->addWidget(m_i2cFullRangeCheck);
    i2cRangeLayout->addSpacing(6);
    i2cRangeLayout->addWidget(m_i2cStartAddrLabel);
    i2cRangeLayout->addWidget(m_i2cStartAddrEdit);
    i2cRangeLayout->addWidget(m_i2cLengthLabel);
    i2cRangeLayout->addWidget(m_i2cLengthEdit);
    i2cRangeLayout->addStretch(1);
    i2cRangeLayout->addWidget(m_i2cReadAllBtn);
    i2cRangeLayout->addWidget(m_i2cWriteAllBtn);
    leftCol->addWidget(m_i2cRangeBar);

    // 3. Operations + Hex editor card
    m_editorCard = new QFrame(this);
    m_editorCard->setObjectName(QStringLiteral("CardPanel"));
    auto *cardLayout = new QVBoxLayout(m_editorCard);
    cardLayout->setContentsMargins(12, 10, 12, 10);
    cardLayout->setSpacing(8);

    // Row 1: Programmer actions
    auto *opsRow = new QHBoxLayout();
    opsRow->setSpacing(6);
    m_loadBtn = new QPushButton(m_editorCard);
    m_saveBtn = new QPushButton(m_editorCard);
    m_readBtn = new QPushButton(m_editorCard);
    m_eraseBtn = new QPushButton(m_editorCard);
    m_writeBtn = new QPushButton(m_editorCard);
    m_writeBtn->setProperty("variant", QStringLiteral("primary"));
    m_verifyBtn = new QPushButton(m_editorCard);
    m_blankBtn = new QPushButton(m_editorCard);
    m_autoEraseVerifyCheck = new QCheckBox(m_editorCard);
    m_autoEraseVerifyCheck->setChecked(false);
    m_abortBtn = new QPushButton(m_editorCard);
    m_abortBtn->setProperty("variant", QStringLiteral("danger"));
    m_abortBtn->setEnabled(false);

    opsRow->addWidget(m_loadBtn);
    opsRow->addWidget(m_saveBtn);
    opsRow->addSpacing(4);
    opsRow->addWidget(m_readBtn);
    opsRow->addWidget(m_eraseBtn);
    opsRow->addWidget(m_writeBtn);
    opsRow->addWidget(m_verifyBtn);
    opsRow->addWidget(m_blankBtn);
    opsRow->addStretch(1);
    opsRow->addWidget(m_autoEraseVerifyCheck);
    opsRow->addWidget(m_abortBtn);
    cardLayout->addLayout(opsRow);

    // Row 2: Progress + speed stats
    auto *statRow = new QHBoxLayout();
    statRow->setSpacing(10);
    m_progressBar = new QProgressBar(m_editorCard);
    m_progressBar->setRange(0, 100);
    m_progressBar->setValue(0);
    m_statsLabel = new QLabel(m_editorCard);
    m_statsLabel->setObjectName(QStringLiteral("MutedLabel"));
    statRow->addWidget(m_progressBar, 1);
    statRow->addWidget(m_statsLabel);
    cardLayout->addLayout(statRow);

    // Row 3: Hex editor tools (Edit Mode, Goto, Find, Undo, Redo, Fill Sel, Discard, Fill 0xFF)
    auto *toolsRow = new QHBoxLayout();
    toolsRow->setSpacing(6);
    m_editModeBtn = new QPushButton(m_editorCard);
    m_editModeBtn->setCheckable(true);
    m_editModeBtn->setChecked(false);
    m_gotoEdit = new QLineEdit(m_editorCard);
    m_gotoEdit->setMaximumWidth(115);
    m_gotoBtn = new QPushButton(m_editorCard);
    m_findEdit = new QLineEdit(m_editorCard);
    m_findEdit->setMaximumWidth(165);
    m_findHexCheck = new QCheckBox(m_editorCard);
    m_findBtn = new QPushButton(m_editorCard);
    m_undoBtn = new QPushButton(m_editorCard);
    m_redoBtn = new QPushButton(m_editorCard);
    m_fillSelBtn = new QPushButton(m_editorCard);
    m_discardEditsBtn = new QPushButton(m_editorCard);
    m_fillBtn = new QPushButton(m_editorCard);

    toolsRow->addWidget(m_editModeBtn);
    toolsRow->addSpacing(4);
    toolsRow->addWidget(m_gotoEdit);
    toolsRow->addWidget(m_gotoBtn);
    toolsRow->addSpacing(4);
    toolsRow->addWidget(m_findEdit);
    toolsRow->addWidget(m_findHexCheck);
    toolsRow->addWidget(m_findBtn);
    toolsRow->addStretch(1);
    toolsRow->addWidget(m_undoBtn);
    toolsRow->addWidget(m_redoBtn);
    toolsRow->addWidget(m_fillSelBtn);
    toolsRow->addWidget(m_discardEditsBtn);
    toolsRow->addWidget(m_fillBtn);
    cardLayout->addLayout(toolsRow);

    // Row 4: Virtual-scroll 32MB+ QPainter Hex Editor
    m_hexFrame = new QFrame(m_editorCard);
    m_hexFrame->setObjectName(QStringLiteral("TerminalFrame"));
    m_hexFrame->setAcceptDrops(true);
    m_hexFrame->installEventFilter(this);
    auto *hexFrameLayout = new QVBoxLayout(m_hexFrame);
    hexFrameLayout->setContentsMargins(1, 1, 1, 1);
    m_hexEditor = new HexEditorWidget(m_doc.get(), m_hexFrame);
    m_hexEditor->setFileDropEnabled(true);
    hexFrameLayout->addWidget(m_hexEditor, 1);
    cardLayout->addWidget(m_hexFrame, 1);

    // Row 5: Cursor/CRC bar + result text
    auto *bottomRow = new QHBoxLayout();
    bottomRow->setSpacing(10);
    m_hexInfoLabel = new QLabel(m_editorCard);
    m_hexInfoLabel->setObjectName(QStringLiteral("SerialStatsLabel"));
    m_opResultLabel = new QLabel(m_editorCard);
    m_opResultLabel->setObjectName(QStringLiteral("MutedLabel"));
    bottomRow->addWidget(m_hexInfoLabel, 1);
    bottomRow->addWidget(m_opResultLabel);
    cardLayout->addLayout(bottomRow);

    leftCol->addWidget(m_editorCard, 1);
    outerLayout->addLayout(leftCol, 1);

    m_pinoutWidget = new PinoutDiagramWidget(this);
    outerLayout->addWidget(m_pinoutWidget, 0);

    // Wiring UI
    connect(m_busCombo,
            qOverload<int>(&QComboBox::currentIndexChanged),
            this,
            &FlashPage::onBusTypeChanged);
    connect(m_vendorCombo,
            qOverload<int>(&QComboBox::currentIndexChanged),
            this,
            &FlashPage::onVendorFilterChanged);
    connect(m_chipFilterEdit, &QLineEdit::textChanged, this, &FlashPage::onChipFilterChanged);
    connect(m_modelCombo,
            qOverload<int>(&QComboBox::currentIndexChanged),
            this,
            &FlashPage::onModelChanged);

    connect(m_jedecBtn, &QPushButton::clicked, this, &FlashPage::onIdentifyClicked);
    connect(m_loadBtn, &QPushButton::clicked, this, &FlashPage::onLoadFileClicked);
    connect(m_saveBtn, &QPushButton::clicked, this, &FlashPage::onSaveFileClicked);
    connect(m_readBtn, &QPushButton::clicked, this, &FlashPage::onReadClicked);
    connect(m_eraseBtn, &QPushButton::clicked, this, &FlashPage::onEraseClicked);
    connect(m_writeBtn, &QPushButton::clicked, this, &FlashPage::onWriteClicked);
    connect(m_verifyBtn, &QPushButton::clicked, this, &FlashPage::onVerifyClicked);
    connect(m_blankBtn, &QPushButton::clicked, this, &FlashPage::onBlankCheckClicked);
    connect(m_abortBtn, &QPushButton::clicked, this, &FlashPage::onAbortClicked);
    connect(m_i2cFullRangeCheck, &QCheckBox::toggled, this, &FlashPage::onI2cFullRangeToggled);
    connect(m_i2cReadAllBtn, &QPushButton::clicked, this, &FlashPage::onI2cReadAllClicked);
    connect(m_i2cWriteAllBtn, &QPushButton::clicked, this, &FlashPage::onI2cWriteAllClicked);

    connect(m_editModeBtn, &QPushButton::toggled, this, &FlashPage::onEditModeToggled);
    connect(m_gotoBtn, &QPushButton::clicked, this, &FlashPage::onGotoClicked);
    connect(m_gotoEdit, &QLineEdit::returnPressed, this, &FlashPage::onGotoClicked);
    connect(m_findBtn, &QPushButton::clicked, this, &FlashPage::onFindClicked);
    connect(m_findEdit, &QLineEdit::returnPressed, this, &FlashPage::onFindClicked);
    connect(m_undoBtn, &QPushButton::clicked, m_hexEditor, &HexEditorWidget::undoEdit);
    connect(m_redoBtn, &QPushButton::clicked, m_hexEditor, &HexEditorWidget::redoEdit);
    connect(m_fillSelBtn, &QPushButton::clicked, this, [this]() {
        uint32_t s = 0;
        uint32_t e = 0;
        if (m_hexEditor->selectionRange(s, e))
        {
            onFillSelectionClicked(s, e);
        }
    });
    connect(m_discardEditsBtn, &QPushButton::clicked, this, &FlashPage::onDiscardEditsClicked);
    connect(m_fillBtn, &QPushButton::clicked, this, &FlashPage::onFillBlankClicked);

    connect(m_hexEditor, &HexEditorWidget::cursorChanged, this, &FlashPage::updateHexStatusBar);
    connect(m_hexEditor, &HexEditorWidget::documentEdited, this, [this]() {
        setLocked(m_globalLocked);
        updateHexStatusBar(m_hexEditor->cursorOffset(), m_doc->byteAt(m_hexEditor->cursorOffset()),
                           m_doc->isModified(m_hexEditor->cursorOffset()));
    });
    connect(m_hexEditor, &HexEditorWidget::fillSelectionRequested, this,
            &FlashPage::onFillSelectionClicked);
    connect(m_hexEditor, &HexEditorWidget::gotoAddressRequested, this, [this]() {
        m_gotoEdit->setFocus();
        m_gotoEdit->selectAll();
    });
    connect(m_hexEditor, &HexEditorWidget::fileDropped, this, &FlashPage::loadBufferFromFile);

    // Wiring DeviceManager signals
    auto &dm = DeviceManager::instance();
    connect(&dm, &DeviceManager::flashProgressChanged, this,
            [this](int percent, const QString &stageText, double speedKBps, double elapsedSec) {
                m_progressBar->setValue(qBound(0, percent, 100));
                updateStatsText(speedKBps, elapsedSec, stageText);
            });
    connect(&dm, &DeviceManager::flashIdentifyFinished, this,
            [this](bool ok, quint32 jedecOrAddr, const ProgrammerProtocol::SfdpInfo &sfdp,
                   const QString &summary) {
                setOperationBusy(false);
                m_progressBar->setValue(ok ? 100 : 0);
                m_opResultLabel->setText(summary);
                const ThemePalette &pal = ThemeManager::instance().palette();
                m_opResultLabel->setStyleSheet(QStringLiteral("color: %1; font-weight: 600;")
                                                   .arg(ok ? pal.success.name() : pal.danger.name()));
                if (ok && static_cast<PinoutMode>(m_busCombo->currentData().toInt()) == PinoutMode::Spi)
                {
                    const ChipEntry *dbMatch = m_db.findByJedecId(jedecOrAddr);
                    const auto resolved = ChipDatabase::synthesizeSpiChip(jedecOrAddr, sfdp, dbMatch);
                    if (resolved.has_value())
                    {
                        ChipEntry chosen = *resolved;
                        if (chosen.vendor.trimmed().isEmpty())
                        {
                            chosen.vendor = QStringLiteral("Generic");
                        }

                        // Ensure dynamically synthesized chips are tracked if not present in JSON DB
                        bool inDb = false;
                        for (const ChipEntry &dbChip : m_db.chipsForBus(PinoutMode::Spi))
                        {
                            if (dbChip.name == chosen.name &&
                                dbChip.capacityBytes == chosen.capacityBytes)
                            {
                                inDb = true;
                                chosen.vendor = dbChip.vendor;
                                break;
                            }
                        }
                        if (!inDb)
                        {
                            bool updated = false;
                            for (int i = 0; i < m_detectedChips.size(); ++i)
                            {
                                if (m_detectedChips.at(i).name == chosen.name &&
                                    m_detectedChips.at(i).capacityBytes == chosen.capacityBytes)
                                {
                                    m_detectedChips[i] = chosen;
                                    updated = true;
                                    break;
                                }
                            }
                            if (!updated)
                            {
                                m_detectedChips.prepend(chosen);
                            }
                        }

                        // Auto-select detected vendor & chip model
                        rebuildVendorList(PinoutMode::Spi);
                        m_chipFilterEdit->blockSignals(true);
                        m_chipFilterEdit->clear();
                        m_chipFilterEdit->blockSignals(false);

                        int vendorIdx = -1;
                        for (int i = 1; i < m_vendorCombo->count(); ++i)
                        {
                            if (m_vendorCombo->itemData(i).toString().compare(
                                    chosen.vendor, Qt::CaseInsensitive) == 0)
                            {
                                vendorIdx = i;
                                break;
                            }
                        }
                        m_vendorCombo->blockSignals(true);
                        m_vendorCombo->setCurrentIndex(vendorIdx > 0 ? vendorIdx : 0);
                        m_vendorCombo->blockSignals(false);

                        rebuildModelList();
                        int targetIdx = -1;
                        for (int i = 0; i < m_currentChips.size(); ++i)
                        {
                            if (m_currentChips.at(i).name == chosen.name &&
                                m_currentChips.at(i).capacityBytes == chosen.capacityBytes)
                            {
                                m_currentChips[i] = chosen;
                                m_modelCombo->setItemText(i, chosen.displayName());
                                targetIdx = i;
                                break;
                            }
                        }
                        if (targetIdx >= 0)
                        {
                            if (m_modelCombo->currentIndex() != targetIdx)
                            {
                                m_modelCombo->setCurrentIndex(targetIdx);
                            }
                            else
                            {
                                onModelChanged(targetIdx);
                            }
                        }
                        m_opResultLabel->setText(QStringLiteral("%1 -> %2 / %3")
                                                     .arg(summary, chosen.vendor, chosen.displayName()));
                    }
                }
            });
    connect(&dm, &DeviceManager::flashReadFinished, this,
            [this](bool ok, const QByteArray &data, const QString &message, double speedKBps,
                   double elapsedSec) {
                setOperationBusy(false);
                m_progressBar->setValue(ok ? 100 : 0);
                updateStatsText(speedKBps, elapsedSec);
                m_opResultLabel->setText(message);
                const ThemePalette &pal = ThemeManager::instance().palette();
                m_opResultLabel->setStyleSheet(QStringLiteral("color: %1; font-weight: 600;")
                                                   .arg(ok ? pal.success.name() : pal.danger.name()));
                if (ok)
                {
                    m_hasLoadedData = true;
                    m_bufferBaseAddr = m_pendingReadBaseAddr;
                    m_doc->setData(data);
                    m_hexEditor->setBaseAddress(m_bufferBaseAddr);
                    m_hexEditor->refreshFromDocument();
                    m_undoBtn->setEnabled(false);
                    m_redoBtn->setEnabled(false);
                    setLocked(m_globalLocked);
                }
            });
    connect(&dm, &DeviceManager::flashOperationFinished, this,
            [this](bool ok, const QString &message, double speedKBps, double elapsedSec) {
                setOperationBusy(false);
                m_progressBar->setValue(ok ? 100 : 0);
                updateStatsText(speedKBps, elapsedSec);
                m_opResultLabel->setText(message);
                const ThemePalette &pal = ThemeManager::instance().palette();
                m_opResultLabel->setStyleSheet(QStringLiteral("color: %1; font-weight: 600;")
                                                   .arg(ok ? pal.success.name() : pal.danger.name()));
            });

    retranslateUi();
    onBusTypeChanged();
}

void FlashPage::setLocked(bool locked)
{
    m_globalLocked = locked;
    m_chipGroup->setEnabled(!locked);

    const bool controlsEnabled = !locked && !m_flashOpRunning;
    const ChipEntry chip = currentChip();
    const auto busMode = static_cast<PinoutMode>(m_busCombo->currentData().toInt());
    const bool isI2c = (busMode == PinoutMode::I2c);
    const bool showPreErase = (chip.category == ChipCategory::SpiFlash);
    const bool exceedsChip =
        chip.isValid() &&
        (static_cast<uint64_t>(m_bufferBaseAddr) + m_doc->size() > chip.capacityBytes);
    const bool writeAllExceeds = chip.isValid() && m_doc->size() > chip.capacityBytes;

    m_loadBtn->setEnabled(controlsEnabled);
    m_saveBtn->setEnabled(controlsEnabled);
    m_readBtn->setEnabled(controlsEnabled);
    m_eraseBtn->setEnabled(controlsEnabled);
    m_writeBtn->setEnabled(controlsEnabled && !m_doc->isEmpty() && !exceedsChip);
    m_writeBtn->setToolTip(
        exceedsChip
            ? tr("Write disabled: buffer (%1 bytes) exceeds selected chip capacity (%2)")
                  .arg(m_doc->size())
                  .arg(ChipEntry::formatCapacity(chip.capacityBytes))
            : QString());
    m_verifyBtn->setEnabled(controlsEnabled);
    m_blankBtn->setEnabled(controlsEnabled);
    m_autoEraseVerifyCheck->setVisible(showPreErase);
    m_autoEraseVerifyCheck->setEnabled(controlsEnabled && showPreErase);

    if (m_i2cRangeBar)
    {
        m_i2cRangeBar->setVisible(isI2c);
        m_i2cRangeBar->setEnabled(controlsEnabled);
        const bool rangeEditable = controlsEnabled && isI2c && !m_i2cFullRangeCheck->isChecked();
        m_i2cStartAddrEdit->setEnabled(rangeEditable);
        m_i2cLengthEdit->setEnabled(rangeEditable);
        m_i2cReadAllBtn->setEnabled(controlsEnabled && isI2c);
        m_i2cWriteAllBtn->setEnabled(controlsEnabled && isI2c && !m_doc->isEmpty() && !writeAllExceeds);
    }

    const bool editable = controlsEnabled && !m_hexEditor->isReadOnly();
    m_editModeBtn->setEnabled(controlsEnabled);
    m_fillBtn->setEnabled(editable);
    m_fillSelBtn->setEnabled(editable && !m_doc->isEmpty());
    m_discardEditsBtn->setEnabled(controlsEnabled && m_doc->modifiedCount() > 0);
    m_undoBtn->setEnabled(editable && m_doc->canUndo());
    m_redoBtn->setEnabled(editable && m_doc->canRedo());
    m_hexEditor->setEnabled(controlsEnabled);
    m_hexEditor->setFileDropEnabled(controlsEnabled);
    m_abortBtn->setEnabled(m_flashOpRunning);
}

void FlashPage::setOperationBusy(bool busy)
{
    m_flashOpRunning = busy;
    setLocked(m_globalLocked);
}

void FlashPage::changeEvent(QEvent *event)
{
    if (event && event->type() == QEvent::LanguageChange)
    {
        retranslateUi();
    }
    QWidget::changeEvent(event);
}

bool FlashPage::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_hexFrame && event)
    {
        const bool canDrop = !m_globalLocked && !m_flashOpRunning;
        if (event->type() == QEvent::DragEnter)
        {
            auto *de = static_cast<QDragEnterEvent *>(event);
            if (canDrop && !firstDroppedFile(de->mimeData()).isEmpty())
            {
                de->acceptProposedAction();
                return true;
            }
        }
        else if (event->type() == QEvent::DragMove)
        {
            auto *de = static_cast<QDragMoveEvent *>(event);
            if (canDrop && !firstDroppedFile(de->mimeData()).isEmpty())
            {
                de->acceptProposedAction();
                return true;
            }
        }
        else if (event->type() == QEvent::Drop)
        {
            auto *de = static_cast<QDropEvent *>(event);
            const QString dropped = firstDroppedFile(de->mimeData());
            if (canDrop && !dropped.isEmpty())
            {
                de->acceptProposedAction();
                loadBufferFromFile(dropped);
                return true;
            }
        }
    }
    return QWidget::eventFilter(watched, event);
}

void FlashPage::retranslateUi()
{
    m_titleLabel->setText(tr("SPI Flash & EEPROM Programmer"));
    m_subtitleLabel->setText(
        tr("Hardware SPI2 (up to 18 MHz) and software I2C (24xx)"));

    m_chipGroup->setTitle(tr("Chip & Bus Configuration"));
    m_busLabel->setText(tr("Bus Type:"));
    m_busCombo->setItemText(0, tr("25/95 SPI Flash/EEPROM"));
    m_busCombo->setItemText(1, tr("24xx I2C EEPROM"));
    m_clockLabel->setText(tr("Clock:"));
    m_vendorLabel->setText(tr("Vendor:"));
    if (m_vendorCombo->count() > 0 && m_vendorCombo->itemData(0).toString().isEmpty())
    {
        m_vendorCombo->setItemText(0, tr("All Vendors"));
    }
    m_chipFilterEdit->setPlaceholderText(tr("Filter model..."));
    m_modelLabel->setText(tr("Chip Model:"));

    const auto mode = static_cast<PinoutMode>(m_busCombo->currentData().toInt());
    m_jedecBtn->setText(mode == PinoutMode::I2c ? tr("Probe I2C")
                                                : tr("Auto Identify (SFDP/JEDEC)"));

    m_i2cBannerText->setText(
        tr("I2C Warning: CN1 has no onboard pull-ups. Ensure external pull-up resistors and VREF are connected."));
    m_i2cFullRangeCheck->setText(tr("Full Chip"));
    m_i2cStartAddrLabel->setText(tr("Start Addr:"));
    m_i2cStartAddrEdit->setPlaceholderText(QStringLiteral("0x0000"));
    m_i2cLengthLabel->setText(tr("Length (B):"));
    m_i2cReadAllBtn->setText(tr("Read All"));
    m_i2cWriteAllBtn->setText(tr("Write All"));

    m_loadBtn->setText(tr("Load File"));
    m_saveBtn->setText(tr("Save File"));
    m_readBtn->setText(tr("Read"));
    m_eraseBtn->setText(tr("Erase"));
    m_writeBtn->setText(tr("Write"));
    m_verifyBtn->setText(tr("Verify"));
    m_blankBtn->setText(tr("Blank Check"));
    m_abortBtn->setText(tr("Abort"));
    m_autoEraseVerifyCheck->setText(tr("Full Erase Before Write"));
    m_autoEraseVerifyCheck->setToolTip(
        tr("Checked: full chip erase (0xC7) before SPI Flash write. Unchecked: erase only the written range."));

    m_editModeBtn->setText(tr("Edit Mode"));
    m_gotoEdit->setPlaceholderText(tr("Addr e.g. 0x1000"));
    m_gotoBtn->setText(tr("Go"));
    m_findEdit->setPlaceholderText(tr("Search text / hex..."));
    m_findHexCheck->setText(tr("HEX"));
    m_findBtn->setText(tr("Find"));
    m_undoBtn->setText(tr("Undo"));
    m_redoBtn->setText(tr("Redo"));
    m_fillSelBtn->setText(tr("Fill Sel"));
    m_discardEditsBtn->setText(tr("Discard Edits"));
    m_fillBtn->setText(tr("Fill 0xFF"));

    if (!m_flashOpRunning)
    {
        m_statsLabel->setText(tr("Speed: -- KB/s   |   Elapsed: 0.0 s"));
    }
    updateHexStatusBar(m_hexEditor->cursorOffset(), m_doc->byteAt(m_hexEditor->cursorOffset()),
                       m_doc->isModified(m_hexEditor->cursorOffset()));
    setLocked(m_globalLocked);
}

void FlashPage::rebuildClockList(PinoutMode mode)
{
    m_clockCombo->clear();
    if (mode == PinoutMode::Spi)
    {
        m_clockCombo->addItem(QStringLiteral("18 MHz"), 18000000U);
        m_clockCombo->addItem(QStringLiteral("9 MHz"), 9000000U);
        m_clockCombo->addItem(QStringLiteral("4.5 MHz"), 4500000U);
        m_clockCombo->addItem(QStringLiteral("2.25 MHz"), 2250000U);
        m_clockCombo->addItem(QStringLiteral("1.125 MHz"), 1125000U);
        m_clockCombo->addItem(QStringLiteral("562.5 kHz"), 562500U);
        m_clockCombo->setCurrentIndex(1); // 9 MHz default
    }
    else
    {
        m_clockCombo->addItem(QStringLiteral("400 kHz"), 400000U);
        m_clockCombo->addItem(QStringLiteral("200 kHz"), 200000U);
        m_clockCombo->addItem(QStringLiteral("100 kHz"), 100000U);
        m_clockCombo->addItem(QStringLiteral("50 kHz"), 50000U);
        m_clockCombo->addItem(QStringLiteral("20 kHz"), 20000U);
        m_clockCombo->setCurrentIndex(2); // 100 kHz default
    }
}

void FlashPage::rebuildVendorList(PinoutMode mode)
{
    const QString prevVendor = m_vendorCombo->currentData().toString();
    QStringList vendors = m_db.vendorsForBus(mode);
    for (const ChipEntry &det : m_detectedChips)
    {
        if (det.busPinoutMode() == mode && !det.vendor.trimmed().isEmpty() &&
            !vendors.contains(det.vendor, Qt::CaseInsensitive))
        {
            vendors.push_back(det.vendor);
        }
    }

    m_vendorCombo->blockSignals(true);
    m_vendorCombo->clear();
    m_vendorCombo->addItem(tr("All Vendors"), QString());
    int restoreIdx = 0;
    for (const QString &v : vendors)
    {
        m_vendorCombo->addItem(v, v);
        if (!prevVendor.isEmpty() && v.compare(prevVendor, Qt::CaseInsensitive) == 0)
        {
            restoreIdx = m_vendorCombo->count() - 1;
        }
    }
    m_vendorCombo->setCurrentIndex(restoreIdx);
    m_vendorCombo->blockSignals(false);
}

void FlashPage::rebuildModelList()
{
    const auto mode = static_cast<PinoutMode>(m_busCombo->currentData().toInt());
    const QString vendorFilter = m_vendorCombo->currentData().toString();
    const QString keyword = m_chipFilterEdit->text().trimmed();
    const QString prevName = currentChip().name;

    m_currentChips.clear();
    for (const ChipEntry &det : m_detectedChips)
    {
        if (det.busPinoutMode() != mode)
        {
            continue;
        }
        if (!vendorFilter.isEmpty() &&
            det.vendor.compare(vendorFilter, Qt::CaseInsensitive) != 0)
        {
            continue;
        }
        if (!keyword.isEmpty() &&
            !det.name.contains(keyword, Qt::CaseInsensitive) &&
            !det.vendor.contains(keyword, Qt::CaseInsensitive) &&
            !det.jedecIdHex.contains(keyword, Qt::CaseInsensitive))
        {
            continue;
        }
        m_currentChips.push_back(det);
    }
    const QVector<ChipEntry> dbMatches = m_db.filterChips(mode, vendorFilter, keyword);
    for (const ChipEntry &c : dbMatches)
    {
        m_currentChips.push_back(c);
    }

    m_modelCombo->blockSignals(true);
    m_modelCombo->clear();
    int selectIdx = 0;
    for (int i = 0; i < m_currentChips.size(); ++i)
    {
        const ChipEntry &c = m_currentChips.at(i);
        m_modelCombo->addItem(c.displayName());
        if (!prevName.isEmpty() && c.name == prevName)
        {
            selectIdx = i;
        }
        else if (prevName.isEmpty() && mode == PinoutMode::Spi &&
                 c.name == QStringLiteral("W25Q64JV"))
        {
            selectIdx = i;
        }
    }
    if (m_modelCombo->count() > 0)
    {
        m_modelCombo->setCurrentIndex(selectIdx);
    }
    m_modelCombo->blockSignals(false);
    onModelChanged(m_modelCombo->currentIndex());
}

void FlashPage::onBusTypeChanged()
{
    const auto mode = static_cast<PinoutMode>(m_busCombo->currentData().toInt());
    m_pinoutWidget->setMode(mode);
    m_jedecBtn->setEnabled(true);
    m_jedecBtn->setText(mode == PinoutMode::I2c ? tr("Probe I2C")
                                                : tr("Auto Identify (SFDP/JEDEC)"));
    m_i2cBanner->setVisible(mode == PinoutMode::I2c);
    m_i2cRangeBar->setVisible(mode == PinoutMode::I2c);

    m_chipFilterEdit->blockSignals(true);
    m_chipFilterEdit->clear();
    m_chipFilterEdit->blockSignals(false);

    rebuildClockList(mode);
    rebuildVendorList(mode);
    m_vendorCombo->blockSignals(true);
    m_vendorCombo->setCurrentIndex(0);
    m_vendorCombo->blockSignals(false);
    rebuildModelList();
}

void FlashPage::onVendorFilterChanged()
{
    rebuildModelList();
}

void FlashPage::onChipFilterChanged()
{
    rebuildModelList();
}

void FlashPage::updateI2cRangeControls()
{
    const ChipEntry chip = currentChip();
    if (m_i2cFullRangeCheck->isChecked())
    {
        m_i2cStartAddrEdit->setText(QStringLiteral("0x0000"));
        m_i2cLengthEdit->setText(QString::number(chip.isValid() ? chip.capacityBytes : 256U));
    }
    setLocked(m_globalLocked);
}

void FlashPage::onI2cFullRangeToggled(bool fullRange)
{
    Q_UNUSED(fullRange)
    updateI2cRangeControls();
}

bool FlashPage::parseI2cRange(const ChipEntry &chip, uint32_t &startOut, uint32_t &lenOut,
                              QString &errOut) const
{
    if (!chip.isValid())
    {
        errOut = tr("No valid chip selected.");
        return false;
    }
    if (m_i2cFullRangeCheck->isChecked())
    {
        startOut = 0U;
        lenOut = chip.capacityBytes;
        return true;
    }

    const QString startStr = m_i2cStartAddrEdit->text().trimmed();
    bool okStart = false;
    const uint64_t startVal = startStr.toULongLong(&okStart, 0);
    if (!okStart)
    {
        errOut = tr("Invalid start address (use decimal or 0x hex).");
        return false;
    }

    const QString lenStr = m_i2cLengthEdit->text().trimmed();
    bool okLen = false;
    const uint64_t lenVal = lenStr.toULongLong(&okLen, 0);
    if (!okLen || lenVal == 0ULL)
    {
        errOut = tr("Invalid read/write length (must be > 0).");
        return false;
    }

    if (startVal >= chip.capacityBytes || startVal + lenVal > chip.capacityBytes)
    {
        errOut = tr("Range 0x%1 + %2 B exceeds %3 capacity (%4 B).")
                     .arg(startVal, 4, 16, QLatin1Char('0'))
                     .toUpper()
                     .arg(lenVal)
                     .arg(chip.name)
                     .arg(chip.capacityBytes);
        return false;
    }

    startOut = static_cast<uint32_t>(startVal);
    lenOut = static_cast<uint32_t>(lenVal);
    return true;
}

QByteArray FlashPage::extractTargetSlice(uint32_t startAddr, uint32_t len, bool isVerify,
                                         QString &errOut) const
{
    if (m_doc->isEmpty())
    {
        errOut = tr("Buffer is empty.");
        return {};
    }

    if (m_bufferBaseAddr == startAddr)
    {
        const uint32_t take = qMin<uint32_t>(m_doc->size(), len);
        return m_doc->bytes().left(static_cast<qsizetype>(take));
    }

    if (m_bufferBaseAddr == 0U && m_doc->size() > startAddr)
    {
        const uint32_t avail = m_doc->size() - startAddr;
        const uint32_t take = qMin<uint32_t>(avail, len);
        return m_doc->bytes().mid(static_cast<qsizetype>(startAddr), static_cast<qsizetype>(take));
    }

    if (isVerify && m_doc->size() >= len)
    {
        return m_doc->bytes().left(static_cast<qsizetype>(len));
    }

    if (m_doc->size() <= len)
    {
        return m_doc->bytes();
    }

    errOut = tr("Current buffer size (%1 B) starting at 0x%2 cannot cover range 0x%3 (%4 B).")
                 .arg(m_doc->size())
                 .arg(m_bufferBaseAddr, 4, 16, QLatin1Char('0'))
                 .toUpper()
                 .arg(startAddr, 4, 16, QLatin1Char('0'))
                 .toUpper()
                 .arg(len);
    return {};
}

void FlashPage::onModelChanged(int index)
{
    Q_UNUSED(index)
    const ChipEntry chip = currentChip();
    const uint32_t targetCap = chip.isValid() ? chip.capacityBytes : kDefaultBufferFallbackSize;
    if (!m_hasLoadedData && m_doc->modifiedCount() == 0 && m_doc->size() != targetCap)
    {
        m_bufferBaseAddr = 0U;
        m_doc->resizeAndFill(targetCap, 0xFFU);
        m_hexEditor->setBaseAddress(0U);
        m_hexEditor->refreshFromDocument();
        m_undoBtn->setEnabled(false);
        m_redoBtn->setEnabled(false);
    }
    if (m_hasLoadedData && chip.isValid() &&
        static_cast<uint64_t>(m_bufferBaseAddr) + m_doc->size() > chip.capacityBytes)
    {
        const ThemePalette &pal = ThemeManager::instance().palette();
        m_opResultLabel->setStyleSheet(
            QStringLiteral("color: %1; font-weight: 600;").arg(pal.warning.name()));
        m_opResultLabel->setText(
            tr("Warning: loaded buffer (%1 bytes) exceeds selected chip (%2) - write disabled")
                .arg(m_doc->size())
                .arg(ChipEntry::formatCapacity(chip.capacityBytes)));
    }
    updateI2cRangeControls();
}

ChipEntry FlashPage::currentChip() const
{
    const int idx = m_modelCombo->currentIndex();
    if (idx >= 0 && idx < m_currentChips.size())
    {
        return m_currentChips.at(idx);
    }
    return ChipEntry{};
}

quint32 FlashPage::currentClockHz() const
{
    return m_clockCombo->currentData().toUInt();
}

void FlashPage::onIdentifyClicked()
{
    const ChipEntry chip = currentChip();
    if (!chip.isValid())
    {
        return;
    }
    setOperationBusy(true);
    m_progressBar->setValue(0);
    m_opResultLabel->setText(tr("Probing..."));
    DeviceManager::instance().runFlashIdentify(chip, currentClockHz());
}

void FlashPage::loadBufferFromFile(const QString &path)
{
    if (path.isEmpty() || !QFileInfo(path).isFile() || m_globalLocked || m_flashOpRunning)
    {
        return;
    }

    const ChipEntry chip = currentChip();
    QString err;
    if (!m_doc->loadFromFile(path, 0U, &err))
    {
        QMessageBox::warning(this, tr("Load Failed"), err);
        return;
    }

    m_hasLoadedData = true;
    m_bufferBaseAddr = 0U;
    m_hexEditor->setBaseAddress(0U);
    m_hexEditor->refreshFromDocument();
    m_undoBtn->setEnabled(false);
    m_redoBtn->setEnabled(false);
    const QString baseName = QFileInfo(path).fileName();
    if (chip.isValid() && m_doc->size() > chip.capacityBytes)
    {
        const ThemePalette &pal = ThemeManager::instance().palette();
        m_opResultLabel->setStyleSheet(
            QStringLiteral("color: %1; font-weight: 600;").arg(pal.warning.name()));
        m_opResultLabel->setText(
            tr("Loaded %1 (%2 bytes) - Warning: exceeds selected chip (%3)")
                .arg(baseName)
                .arg(m_doc->size())
                .arg(ChipEntry::formatCapacity(chip.capacityBytes)));
    }
    else
    {
        m_opResultLabel->setStyleSheet(QString());
        m_opResultLabel->setText(tr("Loaded %1 (%2 bytes)").arg(baseName).arg(m_doc->size()));
    }
    setLocked(m_globalLocked);
}

void FlashPage::onLoadFileClicked()
{
    const QString path = QFileDialog::getOpenFileName(
        this,
        tr("Load Firmware / EEPROM Image"),
        QString(),
        tr("Firmware & Image Files (*.bin *.hex *.ihex *.ihx *.srec *.s19 *.s28 *.s37 *.mot);;"
           "Binary (*.bin);;"
           "Intel HEX (*.hex *.ihex *.ihx);;"
           "Motorola S-Record (*.srec *.s19 *.s28 *.s37 *.mot);;"
           "All Files (*.*)"));
    if (path.isEmpty())
    {
        return;
    }
    loadBufferFromFile(path);
}

void FlashPage::onSaveFileClicked()
{
    if (m_doc->isEmpty())
    {
        return;
    }
    QString selectedFilter;
    QString path = QFileDialog::getSaveFileName(
        this,
        tr("Save Buffer to File"),
        QStringLiteral("flash_dump.bin"),
        tr("Binary File (*.bin);;Intel HEX (*.hex);;Motorola S-Record (*.srec *.s19 *.s28 *.s37 *.mot);;"
           "Motorola S19 (*.s19);;All Files (*.*)"),
        &selectedFilter);
    if (path.isEmpty())
    {
        return;
    }
    if (QFileInfo(path).suffix().isEmpty())
    {
        if (selectedFilter.contains(QStringLiteral("(*.s19)")))
        {
            path += QStringLiteral(".s19");
        }
        else if (selectedFilter.contains(QStringLiteral("*.srec")))
        {
            path += QStringLiteral(".srec");
        }
        else if (selectedFilter.contains(QStringLiteral("*.hex")))
        {
            path += QStringLiteral(".hex");
        }
        else if (selectedFilter.contains(QStringLiteral("*.bin")))
        {
            path += QStringLiteral(".bin");
        }
    }
    QString err;
    if (!m_doc->saveToFile(path, &err, m_bufferBaseAddr))
    {
        QMessageBox::warning(this, tr("Save Failed"), err);
        return;
    }
    m_opResultLabel->setStyleSheet(QString());
    m_opResultLabel->setText(tr("Saved to %1").arg(path));
}

void FlashPage::onReadClicked()
{
    const ChipEntry chip = currentChip();
    if (!chip.isValid())
    {
        return;
    }

    uint32_t startAddr = 0U;
    uint32_t readLen = 0U;
    if (chip.category == ChipCategory::I2cEeprom && !m_i2cFullRangeCheck->isChecked())
    {
        QString err;
        if (!parseI2cRange(chip, startAddr, readLen, err))
        {
            QMessageBox::warning(this, tr("Invalid Range"), err);
            return;
        }
    }

    m_pendingReadBaseAddr = startAddr;
    setOperationBusy(true);
    m_progressBar->setValue(0);
    m_opResultLabel->clear();
    DeviceManager::instance().runFlashRead(chip, currentClockHz(), startAddr, readLen);
}

void FlashPage::onEraseClicked()
{
    const ChipEntry chip = currentChip();
    if (!chip.isValid())
    {
        return;
    }
    const bool isEeprom = (chip.category == ChipCategory::I2cEeprom ||
                           chip.category == ChipCategory::SpiEeprom);
    const QString prompt =
        isEeprom
            ? tr("EEPROM does not require pre-erase before writing. Fill all bytes of %1 (%2) with 0xFF?")
                  .arg(chip.name, ChipEntry::formatCapacity(chip.capacityBytes))
            : tr("Erase entire %1 (%2)? This cannot be undone.")
                  .arg(chip.name, ChipEntry::formatCapacity(chip.capacityBytes));
    const auto ans = QMessageBox::question(this, tr("Confirm Chip Erase"), prompt);
    if (ans != QMessageBox::Yes)
    {
        return;
    }
    setOperationBusy(true);
    m_progressBar->setValue(0);
    m_opResultLabel->clear();
    DeviceManager::instance().runFlashErase(chip, currentClockHz());
}

void FlashPage::onWriteClicked()
{
    const ChipEntry chip = currentChip();
    if (!chip.isValid() || m_doc->isEmpty())
    {
        return;
    }

    uint32_t startAddr = 0U;
    QByteArray payload = m_doc->bytes();
    if (chip.category == ChipCategory::I2cEeprom && !m_i2cFullRangeCheck->isChecked())
    {
        uint32_t reqLen = 0U;
        QString err;
        if (!parseI2cRange(chip, startAddr, reqLen, err))
        {
            QMessageBox::warning(this, tr("Invalid Range"), err);
            return;
        }
        payload = extractTargetSlice(startAddr, reqLen, false, err);
        if (payload.isEmpty())
        {
            QMessageBox::warning(this, tr("Write Blocked"), err);
            return;
        }
    }

    if (static_cast<uint64_t>(startAddr) + static_cast<uint64_t>(payload.size()) >
        chip.capacityBytes)
    {
        QMessageBox::warning(
            this,
            tr("Write Blocked"),
            tr("Loaded data (%1 bytes) exceeds %2 capacity (%3 bytes). Write is not allowed.")
                .arg(payload.size())
                .arg(chip.name)
                .arg(chip.capacityBytes));
        setLocked(m_globalLocked);
        return;
    }

    const bool fullChipErase =
        (chip.category == ChipCategory::SpiFlash) && m_autoEraseVerifyCheck->isChecked();
    setOperationBusy(true);
    m_progressBar->setValue(0);
    m_opResultLabel->clear();
    DeviceManager::instance().runFlashWrite(
        chip, currentClockHz(), payload, fullChipErase, true, startAddr);
}

void FlashPage::onVerifyClicked()
{
    const ChipEntry chip = currentChip();
    if (!chip.isValid() || m_doc->isEmpty())
    {
        return;
    }

    uint32_t startAddr = 0U;
    QByteArray expected = m_doc->bytes();
    if (chip.category == ChipCategory::I2cEeprom && !m_i2cFullRangeCheck->isChecked())
    {
        uint32_t reqLen = 0U;
        QString err;
        if (!parseI2cRange(chip, startAddr, reqLen, err))
        {
            QMessageBox::warning(this, tr("Invalid Range"), err);
            return;
        }
        expected = extractTargetSlice(startAddr, reqLen, true, err);
        if (expected.isEmpty())
        {
            QMessageBox::warning(this, tr("Invalid Range"), err);
            return;
        }
    }

    setOperationBusy(true);
    m_progressBar->setValue(0);
    m_opResultLabel->clear();
    DeviceManager::instance().runFlashVerify(chip, currentClockHz(), expected, startAddr);
}

void FlashPage::onI2cReadAllClicked()
{
    const ChipEntry chip = currentChip();
    if (!chip.isValid())
    {
        return;
    }
    m_pendingReadBaseAddr = 0U;
    setOperationBusy(true);
    m_progressBar->setValue(0);
    m_opResultLabel->clear();
    DeviceManager::instance().runFlashRead(chip, currentClockHz(), 0U, 0U);
}

void FlashPage::onI2cWriteAllClicked()
{
    const ChipEntry chip = currentChip();
    if (!chip.isValid() || m_doc->isEmpty())
    {
        return;
    }
    if (m_doc->size() > chip.capacityBytes)
    {
        QMessageBox::warning(
            this,
            tr("Write Blocked"),
            tr("Loaded data (%1 bytes) exceeds %2 capacity (%3 bytes). Write is not allowed.")
                .arg(m_doc->size())
                .arg(chip.name)
                .arg(chip.capacityBytes));
        return;
    }
    if (m_bufferBaseAddr != 0U)
    {
        const auto ans = QMessageBox::question(
            this,
            tr("Confirm Full Write"),
            tr("Current buffer was read starting from 0x%1 (%2 bytes). Write it from 0x0000?")
                .arg(m_bufferBaseAddr, 4, 16, QLatin1Char('0'))
                .toUpper()
                .arg(m_doc->size()));
        if (ans != QMessageBox::Yes)
        {
            return;
        }
    }
    setOperationBusy(true);
    m_progressBar->setValue(0);
    m_opResultLabel->clear();
    DeviceManager::instance().runFlashWrite(chip, currentClockHz(), m_doc->bytes(), false, true, 0U);
}

void FlashPage::onBlankCheckClicked()
{
    const ChipEntry chip = currentChip();
    if (!chip.isValid())
    {
        return;
    }
    setOperationBusy(true);
    m_progressBar->setValue(0);
    m_opResultLabel->clear();
    DeviceManager::instance().runFlashBlankCheck(chip, currentClockHz());
}

void FlashPage::onAbortClicked()
{
    DeviceManager::instance().requestAbortFlashOperation();
    m_opResultLabel->setText(tr("Abort requested..."));
}

void FlashPage::onGotoClicked()
{
    const QString txt = m_gotoEdit->text().trimmed();
    if (txt.isEmpty())
    {
        return;
    }
    bool ok = false;
    const uint32_t addr = txt.toUInt(&ok, txt.startsWith(QStringLiteral("0x"), Qt::CaseInsensitive) ? 16 : 16);
    if (!ok || m_doc->isEmpty())
    {
        return;
    }
    uint32_t targetOffset = addr;
    if (addr >= m_bufferBaseAddr && (addr - m_bufferBaseAddr) < m_doc->size())
    {
        targetOffset = addr - m_bufferBaseAddr;
    }
    m_hexEditor->gotoOffset(targetOffset);
    m_hexEditor->setFocus();
}

void FlashPage::onFindClicked()
{
    const QString q = m_findEdit->text();
    if (q.isEmpty() || m_doc->isEmpty())
    {
        return;
    }
    const uint32_t start = (m_hexEditor->cursorOffset() + 1U < m_doc->size())
                               ? (m_hexEditor->cursorOffset() + 1U)
                               : 0U;

    std::optional<uint32_t> hit;
    uint32_t matchLen = 1U;
    if (m_findHexCheck->isChecked())
    {
        const QByteArray pat = QByteArray::fromHex(q.toLatin1());
        if (pat.isEmpty())
        {
            return;
        }
        matchLen = static_cast<uint32_t>(pat.size());
        hit = m_doc->findBytes(pat, start);
        if (!hit && start > 0U)
        {
            hit = m_doc->findBytes(pat, 0U);
        }
    }
    else
    {
        matchLen = static_cast<uint32_t>(q.toUtf8().size());
        hit = m_doc->findAscii(q, start, false);
        if (!hit && start > 0U)
        {
            hit = m_doc->findAscii(q, 0U, false);
        }
    }

    if (hit)
    {
        m_hexEditor->selectRange(*hit, matchLen);
        m_hexEditor->setFocus();
    }
    else
    {
        m_opResultLabel->setText(tr("Pattern not found"));
    }
}

void FlashPage::onFillBlankClicked()
{
    m_hasLoadedData = false;
    m_bufferBaseAddr = 0U;
    const ChipEntry chip = currentChip();
    const uint32_t targetCap = chip.isValid() ? chip.capacityBytes : kDefaultBufferFallbackSize;
    if (m_doc->size() != targetCap)
    {
        m_doc->resizeAndFill(targetCap, 0xFFU);
    }
    else if (!m_doc->isEmpty())
    {
        m_doc->fillAll(0xFFU);
    }
    m_hexEditor->setBaseAddress(0U);
    m_hexEditor->refreshFromDocument();
    setLocked(m_globalLocked);
}

void FlashPage::onEditModeToggled(bool enabled)
{
    m_hexEditor->setReadOnly(!enabled);
    m_editModeBtn->setProperty("variant", enabled ? QStringLiteral("primary") : QString());
    if (QStyle *st = m_editModeBtn->style())
    {
        st->unpolish(m_editModeBtn);
        st->polish(m_editModeBtn);
    }
    m_editModeBtn->update();
    if (enabled)
    {
        m_hexEditor->setFocus();
    }
    setLocked(m_globalLocked);
}

void FlashPage::onFillSelectionClicked(uint32_t startOffset, uint32_t endOffset)
{
    if (m_doc->isEmpty() || m_hexEditor->isReadOnly())
    {
        return;
    }
    const uint32_t s = qMin(startOffset, endOffset);
    const uint32_t e = qMax(startOffset, endOffset);
    const uint32_t len = e - s + 1U;

    bool ok = false;
    const QString hexStr = QInputDialog::getText(
        this,
        tr("Fill Selection"),
        tr("Enter fill byte (hex 00-FF) for 0x%1 .. 0x%2 (%3 bytes):")
            .arg(s, 8, 16, QLatin1Char('0'))
            .arg(e, 8, 16, QLatin1Char('0'))
            .arg(len)
            .toUpper(),
        QLineEdit::Normal,
        QStringLiteral("00"),
        &ok);
    if (!ok || hexStr.trimmed().isEmpty())
    {
        return;
    }

    bool convOk = false;
    const uint val = hexStr.trimmed().toUInt(&convOk, 16);
    if (!convOk || val > 0xFFU)
    {
        QMessageBox::warning(this, tr("Invalid Byte"), tr("Please enter a hex byte between 00 and FF."));
        return;
    }

    m_doc->fillRange(s, len, static_cast<uint8_t>(val));
    m_hexEditor->refreshFromDocument();
    setLocked(m_globalLocked);
}

void FlashPage::onDiscardEditsClicked()
{
    if (m_doc->modifiedCount() == 0)
    {
        return;
    }
    if (QMessageBox::question(
            this,
            tr("Discard Modifications"),
            tr("Revert all %1 modified byte(s) back to original values?")
                .arg(m_doc->modifiedCount())) != QMessageBox::Yes)
    {
        return;
    }
    m_doc->revertAllModifications();
    m_hexEditor->refreshFromDocument();
    setLocked(m_globalLocked);
}

void FlashPage::updateHexStatusBar(uint32_t offset, uint8_t value, bool modified)
{
    const uint32_t physAddr = m_bufferBaseAddr + offset;
    m_hexInfoLabel->setText(
        QStringLiteral("Offset: 0x%1  |  Val: 0x%2%3  |  Size: %4  |  Modified: %5 B")
            .arg(physAddr, 8, 16, QLatin1Char('0'))
            .arg(value, 2, 16, QLatin1Char('0'))
            .arg(modified ? QStringLiteral("*") : QString())
            .arg(ChipEntry::formatCapacity(m_doc->size()))
            .arg(m_doc->modifiedCount()));
}

void FlashPage::updateStatsText(double speedKBps, double elapsedSec, const QString &stageText)
{
    const QString spdStr =
        (speedKBps > 0.01) ? QStringLiteral("%1 KB/s").arg(speedKBps, 0, 'f', 1)
                           : QStringLiteral("-- KB/s");
    if (stageText.isEmpty())
    {
        m_statsLabel->setText(
            tr("Speed: %1   |   Elapsed: %2 s").arg(spdStr).arg(elapsedSec, 0, 'f', 1));
    }
    else
    {
        m_statsLabel->setText(
            QStringLiteral("%1  (%2, %3 s)").arg(stageText, spdStr).arg(elapsedSec, 0, 'f', 1));
    }
}

} // namespace CherryLink
