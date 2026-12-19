#include "modules/dap/DapToolsDialogs.h"

#include "app/ThemeManager.h"
#include "core/AppConfig.h"
#include "modules/dap/DapSidecarClient.h"
#include "modules/flash/ChipDatabase.h"

#include <QAbstractItemView>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QMimeData>
#include <QPushButton>
#include <QStandardPaths>
#include <QTableWidget>
#include <QUrl>
#include <QVBoxLayout>

namespace CherryLink
{
namespace
{

QString dapTr(const char *src)
{
    return QCoreApplication::translate("CherryLink::DapPage", src);
}

QString formatHexAddr(uint64_t addr)
{
    return QStringLiteral("0x%1").arg(addr, 8, 16, QLatin1Char('0')).toUpper();
}

} // namespace

// ============================================================================
// DapReadMemoryDialog
// ============================================================================

DapReadMemoryDialog::DapReadMemoryDialog(uint64_t flashStart,
                                         uint64_t flashSize,
                                         uint64_t ramStart,
                                         uint64_t ramSize,
                                         uint64_t initialAddr,
                                         QWidget *parent)
    : QDialog(parent)
    , m_flashStart(flashStart)
    , m_flashSize(flashSize)
    , m_ramStart(ramStart)
    , m_ramSize(ramSize)
    , m_readAddress(initialAddr)
{
    setWindowTitle(dapTr("Read Target Memory (Address & Length)"));
    setMinimumWidth(460);

    auto *root = new QVBoxLayout(this);
    root->setSpacing(10);

    auto *presetRow = new QHBoxLayout();
    auto *presetLbl = new QLabel(dapTr("Presets:"), this);
    auto *flashBtn = new QPushButton(dapTr("Main Flash"), this);
    auto *ramBtn = new QPushButton(dapTr("RAM"), this);
    ramBtn->setEnabled(ramSize > 0);
    auto *btn256 = new QPushButton(QStringLiteral("256 B"), this);
    auto *btn4k = new QPushButton(QStringLiteral("4 KB"), this);
    auto *btn64k = new QPushButton(QStringLiteral("64 KB"), this);
    presetRow->addWidget(presetLbl);
    presetRow->addWidget(flashBtn);
    presetRow->addWidget(ramBtn);
    presetRow->addWidget(btn256);
    presetRow->addWidget(btn4k);
    presetRow->addWidget(btn64k);
    presetRow->addStretch(1);
    root->addLayout(presetRow);

    auto *addrRow = new QHBoxLayout();
    auto *addrLbl = new QLabel(dapTr("Start Address:"), this);
    m_addrEdit = new QLineEdit(formatHexAddr(initialAddr), this);
    addrRow->addWidget(addrLbl);
    addrRow->addWidget(m_addrEdit, 1);
    root->addLayout(addrRow);

    auto *lenRow = new QHBoxLayout();
    auto *lenLbl = new QLabel(dapTr("Length:"), this);
    const uint64_t defBytes =
        (flashSize > 0) ? qMin<uint64_t>(16ULL * 1024ULL * 1024ULL, flashSize) : 65536ULL;
    m_lenEdit = new QLineEdit(QString::number(qMax<uint64_t>(1ULL, defBytes / 1024ULL)), this);
    m_unitCombo = new QComboBox(this);
    m_unitCombo->addItem(dapTr("Bytes"), 1);
    m_unitCombo->addItem(QStringLiteral("KB"), 1024);
    m_unitCombo->setCurrentIndex(1);
    lenRow->addWidget(lenLbl);
    lenRow->addWidget(m_lenEdit, 1);
    lenRow->addWidget(m_unitCombo);
    root->addLayout(lenRow);

    m_exportCheck = new QCheckBox(dapTr("Export to file after reading"), this);
    root->addWidget(m_exportCheck);

    m_errorLabel = new QLabel(this);
    m_errorLabel->setWordWrap(true);
    const ThemePalette &pal = ThemeManager::instance().palette();
    m_errorLabel->setStyleSheet(QStringLiteral("color: %1; font-weight: 600;").arg(pal.danger.name()));
    m_errorLabel->setVisible(false);
    root->addWidget(m_errorLabel);

    auto *btnRow = new QHBoxLayout();
    btnRow->addStretch(1);
    auto *okBtn = new QPushButton(dapTr("Read Memory"), this);
    okBtn->setProperty("variant", QStringLiteral("primary"));
    auto *cancelBtn = new QPushButton(dapTr("Cancel"), this);
    btnRow->addWidget(okBtn);
    btnRow->addWidget(cancelBtn);
    root->addLayout(btnRow);

    connect(flashBtn, &QPushButton::clicked, this, [this]() {
        m_addrEdit->setText(formatHexAddr(m_flashStart));
        if (m_flashSize > 0)
        {
            const uint64_t bytes = qMin<uint64_t>(16ULL * 1024ULL * 1024ULL, m_flashSize);
            if ((bytes % 1024ULL) == 0ULL)
            {
                m_unitCombo->setCurrentIndex(1);
                m_lenEdit->setText(QString::number(bytes / 1024ULL));
            }
            else
            {
                m_unitCombo->setCurrentIndex(0);
                m_lenEdit->setText(QString::number(bytes));
            }
        }
    });
    connect(ramBtn, &QPushButton::clicked, this, [this]() {
        m_addrEdit->setText(formatHexAddr(m_ramStart));
        if (m_ramSize > 0)
        {
            const uint64_t bytes = qMin<uint64_t>(16ULL * 1024ULL * 1024ULL, m_ramSize);
            if ((bytes % 1024ULL) == 0ULL)
            {
                m_unitCombo->setCurrentIndex(1);
                m_lenEdit->setText(QString::number(bytes / 1024ULL));
            }
            else
            {
                m_unitCombo->setCurrentIndex(0);
                m_lenEdit->setText(QString::number(bytes));
            }
        }
    });
    connect(btn256, &QPushButton::clicked, this, [this]() {
        m_unitCombo->setCurrentIndex(0);
        m_lenEdit->setText(QStringLiteral("256"));
    });
    connect(btn4k, &QPushButton::clicked, this, [this]() {
        m_unitCombo->setCurrentIndex(1);
        m_lenEdit->setText(QStringLiteral("4"));
    });
    connect(btn64k, &QPushButton::clicked, this, [this]() {
        m_unitCombo->setCurrentIndex(1);
        m_lenEdit->setText(QStringLiteral("64"));
    });
    connect(okBtn, &QPushButton::clicked, this, &DapReadMemoryDialog::onAcceptClicked);
    connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);
}

bool DapReadMemoryDialog::exportAfterRead() const
{
    return m_exportCheck && m_exportCheck->isChecked();
}

void DapReadMemoryDialog::onAcceptClicked()
{
    uint64_t addr = 0;
    if (!DapFirmwareMerger::parseAddressOrLength(m_addrEdit->text(), addr))
    {
        m_errorLabel->setText(dapTr("Invalid start address (use decimal or 0x hex)."));
        m_errorLabel->setVisible(true);
        return;
    }

    uint64_t lenUnits = 0;
    if (!DapFirmwareMerger::parseAddressOrLength(m_lenEdit->text(), lenUnits) || lenUnits == 0ULL)
    {
        m_errorLabel->setText(dapTr("Invalid length (must be > 0)."));
        m_errorLabel->setVisible(true);
        return;
    }

    const uint64_t unitMult = m_unitCombo->currentData().toULongLong();
    if (unitMult > 0ULL && lenUnits > (16ULL * 1024ULL * 1024ULL) / unitMult)
    {
        m_errorLabel->setText(dapTr("Read length must be between 1 byte and 16 MB."));
        m_errorLabel->setVisible(true);
        return;
    }

    const uint64_t totalBytes = lenUnits * unitMult;
    if (totalBytes == 0ULL || totalBytes > 16ULL * 1024ULL * 1024ULL)
    {
        m_errorLabel->setText(dapTr("Read length must be between 1 byte and 16 MB."));
        m_errorLabel->setVisible(true);
        return;
    }

    m_readAddress = addr;
    m_readLengthBytes = totalBytes;
    accept();
}

// ============================================================================
// DapMultiFirmwareDialog
// ============================================================================

DapMultiFirmwareDialog::DapMultiFirmwareDialog(DapSidecarClient *sidecar,
                                               uint64_t defaultBaseAddr,
                                               bool targetConnected,
                                               const QString &mergedOutputPath,
                                               QWidget *parent)
    : QDialog(parent)
    , m_sidecar(sidecar)
    , m_defaultBaseAddr(defaultBaseAddr)
    , m_targetConnected(targetConnected)
    , m_mergedOutputPath(mergedOutputPath)
{
    setWindowTitle(dapTr("Multi-Firmware Merge & Program"));
    setMinimumSize(780, 480);
    setAcceptDrops(true);

    auto *root = new QVBoxLayout(this);
    root->setSpacing(10);

    auto *topRow = new QHBoxLayout();
    topRow->setSpacing(6);
    m_addBtn = new QPushButton(dapTr("Add Files..."), this);
    m_addBtn->setProperty("variant", QStringLiteral("primary"));
    m_removeBtn = new QPushButton(dapTr("Remove"), this);
    m_upBtn = new QPushButton(dapTr("Up"), this);
    m_downBtn = new QPushButton(dapTr("Down"), this);
    m_exportBtn = new QPushButton(dapTr("Export Merged..."), this);
    topRow->addWidget(m_addBtn);
    topRow->addWidget(m_removeBtn);
    topRow->addWidget(m_upBtn);
    topRow->addWidget(m_downBtn);
    topRow->addStretch(1);
    topRow->addWidget(m_exportBtn);
    root->addLayout(topRow);

    m_table = new QTableWidget(0, 6, this);
    m_table->setHorizontalHeaderLabels({dapTr("Use"),
                                        dapTr("File Name"),
                                        dapTr("Format"),
                                        dapTr("Base Addr / Segments"),
                                        dapTr("Size"),
                                        dapTr("Status")});
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->verticalHeader()->setVisible(false);
    m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
    m_table->horizontalHeader()->setSectionResizeMode(4, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(5, QHeaderView::ResizeToContents);
    root->addWidget(m_table, 1);

    m_statusLabel = new QLabel(this);
    m_statusLabel->setWordWrap(true);
    root->addWidget(m_statusLabel);

    auto *bottomRow = new QHBoxLayout();
    bottomRow->addStretch(1);
    m_loadPreviewBtn = new QPushButton(dapTr("Load into Preview"), this);
    m_programBtn = new QPushButton(dapTr("Program Merged"), this);
    m_programBtn->setProperty("variant", QStringLiteral("primary"));
    m_closeBtn = new QPushButton(dapTr("Close"), this);
    bottomRow->addWidget(m_loadPreviewBtn);
    bottomRow->addWidget(m_programBtn);
    bottomRow->addWidget(m_closeBtn);
    root->addLayout(bottomRow);

    connect(m_addBtn, &QPushButton::clicked, this, &DapMultiFirmwareDialog::onAddFilesClicked);
    connect(m_removeBtn, &QPushButton::clicked, this, &DapMultiFirmwareDialog::onRemoveClicked);
    connect(m_upBtn, &QPushButton::clicked, this, &DapMultiFirmwareDialog::onMoveUpClicked);
    connect(m_downBtn, &QPushButton::clicked, this, &DapMultiFirmwareDialog::onMoveDownClicked);
    connect(m_exportBtn, &QPushButton::clicked, this, &DapMultiFirmwareDialog::onExportMergedClicked);
    connect(m_loadPreviewBtn, &QPushButton::clicked, this, &DapMultiFirmwareDialog::onLoadPreviewClicked);
    connect(m_programBtn, &QPushButton::clicked, this, &DapMultiFirmwareDialog::onProgramMergedClicked);
    connect(m_closeBtn, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_table, &QTableWidget::itemChanged, this, &DapMultiFirmwareDialog::onTableItemChanged);

    restoreEntries();
}

void DapMultiFirmwareDialog::dragEnterEvent(QDragEnterEvent *event)
{
    if (event->mimeData() && event->mimeData()->hasUrls())
    {
        for (const QUrl &url : event->mimeData()->urls())
        {
            if (url.isLocalFile() && QFileInfo(url.toLocalFile()).isFile())
            {
                event->acceptProposedAction();
                return;
            }
        }
    }
}

void DapMultiFirmwareDialog::dropEvent(QDropEvent *event)
{
    if (!event->mimeData() || !event->mimeData()->hasUrls())
    {
        return;
    }
    bool added = false;
    for (const QUrl &url : event->mimeData()->urls())
    {
        const QString p = url.toLocalFile();
        if (QFileInfo(p).isFile())
        {
            addFileEntry(p, m_defaultBaseAddr, true, true);
            added = true;
        }
    }
    if (added)
    {
        refreshTable();
        revalidateAndUpdateStatus();
        saveEntries();
    }
}

void DapMultiFirmwareDialog::restoreEntries()
{
    const QString jsonStr = AppConfig::instance().dapMultiFirmwareJson();
    if (!jsonStr.isEmpty())
    {
        const QJsonDocument doc = QJsonDocument::fromJson(jsonStr.toUtf8());
        if (doc.isArray())
        {
            for (const QJsonValue &v : doc.array())
            {
                const QJsonObject o = v.toObject();
                const QString path = o.value(QStringLiteral("path")).toString();
                if (path.isEmpty())
                {
                    continue;
                }
                uint64_t base = m_defaultBaseAddr;
                (void)DapFirmwareMerger::parseAddressOrLength(
                    o.value(QStringLiteral("base")).toString(), base);
                const bool enabled = o.value(QStringLiteral("enabled")).toBool(true);
                addFileEntry(path, base, enabled, true);
            }
        }
    }
    refreshTable();
    revalidateAndUpdateStatus();
}

void DapMultiFirmwareDialog::saveEntries() const
{
    QJsonArray arr;
    for (const FirmwareEntry &e : m_entries)
    {
        QJsonObject o;
        o.insert(QStringLiteral("path"), e.filePath);
        o.insert(QStringLiteral("base"), formatHexAddr(e.binBaseAddr));
        o.insert(QStringLiteral("enabled"), e.enabled);
        arr.append(o);
    }
    AppConfig::instance().setDapMultiFirmwareJson(
        QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Compact)));
}

void DapMultiFirmwareDialog::addFileEntry(const QString &path,
                                          uint64_t binBase,
                                          bool enabled,
                                          bool suppressRefresh)
{
    FirmwareEntry e;
    e.filePath = path;
    e.binBaseAddr = binBase;
    e.enabled = enabled;
    const int row = m_entries.size();
    m_entries.push_back(e);
    resolveEntry(row);
    if (!suppressRefresh)
    {
        refreshTable();
        revalidateAndUpdateStatus();
        saveEntries();
    }
}

void DapMultiFirmwareDialog::resolveEntry(int row)
{
    if (row < 0 || row >= m_entries.size())
    {
        return;
    }
    FirmwareEntry &e = m_entries[row];
    e.segments.clear();
    e.resolved = false;

    if (!QFileInfo::exists(e.filePath))
    {
        e.format = QStringLiteral("?");
        e.statusText = dapTr("File not found");
        return;
    }

    if (DapFirmwareMerger::isElfPath(e.filePath))
    {
        e.format = QStringLiteral("ELF");
        if (!m_sidecar)
        {
            e.statusText = dapTr("Sidecar unavailable");
            return;
        }
        QString err;
        if (!m_sidecar->ensureStarted(&err))
        {
            e.statusText = err;
            return;
        }
        e.statusText = dapTr("Parsing ELF...");

        const QString tempRoot = QStandardPaths::writableLocation(QStandardPaths::TempLocation);
        const QString previewPath =
            QDir(tempRoot).filePath(QStringLiteral("cherrylink_elf_merge_%1.bin").arg(row));
        QFile::remove(previewPath);

        QJsonObject params;
        params.insert(QStringLiteral("path"), e.filePath);
        params.insert(QStringLiteral("base_address"), static_cast<qint64>(e.binBaseAddr));
        params.insert(QStringLiteral("output_path"), previewPath);

        const QString expectedPath = e.filePath;
        m_sidecar->sendRequest(
            QStringLiteral("inspect_firmware"),
            params,
            [this, expectedPath, previewPath](bool ok, const QJsonObject &res, const QString &rerr) {
                int targetRow = -1;
                for (int i = 0; i < m_entries.size(); ++i)
                {
                    if (m_entries.at(i).filePath == expectedPath)
                    {
                        targetRow = i;
                        break;
                    }
                }
                if (targetRow < 0)
                {
                    QFile::remove(previewPath);
                    return;
                }
                FirmwareEntry &entry = m_entries[targetRow];
                if (!ok)
                {
                    entry.resolved = false;
                    entry.statusText = rerr;
                }
                else
                {
                    const QString outPath = res.value(QStringLiteral("output_path")).toString();
                    QFile f(outPath);
                    if (!f.open(QIODevice::ReadOnly))
                    {
                        entry.resolved = false;
                        entry.statusText = dapTr("Failed to read parsed ELF preview");
                    }
                    else
                    {
                        const uint64_t flatBase = static_cast<uint64_t>(
                            res.value(QStringLiteral("base_address")).toVariant().toLongLong());
                        const QByteArray bytes = f.readAll();
                        entry.segments.clear();
                        entry.segments.push_back(
                            {flatBase, bytes, QFileInfo(entry.filePath).fileName()});
                        entry.resolved = !bytes.isEmpty();
                        entry.statusText = dapTr("OK (%1 seg)").arg(1);
                    }
                }
                QFile::remove(previewPath);
                refreshTable();
                revalidateAndUpdateStatus();
            });
        return;
    }

    QString fmt;
    QString err;
    QVector<DapFirmwareMerger::FirmwareSegment> segs;
    if (!DapFirmwareMerger::parseFirmwareFileSegments(e.filePath, e.binBaseAddr, fmt, segs, &err))
    {
        e.format = fmt.isEmpty() ? QStringLiteral("?") : fmt;
        e.statusText = err;
        e.resolved = false;
        return;
    }
    e.format = fmt;
    e.segments = segs;
    e.resolved = true;
    e.statusText = dapTr("OK (%1 seg)").arg(segs.size());
}

void DapMultiFirmwareDialog::refreshTable()
{
    m_updatingTable = true;
    const int prevRow = m_table->currentRow();
    m_table->setRowCount(m_entries.size());

    for (int r = 0; r < m_entries.size(); ++r)
    {
        const FirmwareEntry &e = m_entries.at(r);

        auto *chkItem = new QTableWidgetItem();
        chkItem->setFlags(Qt::ItemIsUserCheckable | Qt::ItemIsEnabled | Qt::ItemIsSelectable);
        chkItem->setCheckState(e.enabled ? Qt::Checked : Qt::Unchecked);
        m_table->setItem(r, 0, chkItem);

        auto *nameItem = new QTableWidgetItem(QFileInfo(e.filePath).fileName());
        nameItem->setToolTip(e.filePath);
        nameItem->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
        m_table->setItem(r, 1, nameItem);

        auto *fmtItem = new QTableWidgetItem(e.format);
        fmtItem->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
        m_table->setItem(r, 2, fmtItem);

        QString addrSummary;
        quint64 totalBytes = 0;
        if (e.format == QStringLiteral("BIN"))
        {
            addrSummary = formatHexAddr(e.binBaseAddr);
        }
        else if (!e.segments.isEmpty())
        {
            QStringList ranges;
            for (const auto &seg : e.segments)
            {
                ranges.push_back(QStringLiteral("%1..%2")
                                     .arg(formatHexAddr(seg.address),
                                          formatHexAddr(seg.address + static_cast<uint64_t>(seg.data.size()))));
            }
            addrSummary = ranges.join(QStringLiteral(", "));
        }
        else
        {
            addrSummary = QStringLiteral("-");
        }
        for (const auto &seg : e.segments)
        {
            totalBytes += static_cast<quint64>(seg.data.size());
        }

        auto *addrItem = new QTableWidgetItem(addrSummary);
        if (e.format == QStringLiteral("BIN"))
        {
            addrItem->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsEditable);
            addrItem->setToolTip(dapTr("Double-click to edit BIN base address (0x...)"));
        }
        else
        {
            addrItem->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
            addrItem->setToolTip(addrSummary);
        }
        m_table->setItem(r, 3, addrItem);

        auto *sizeItem = new QTableWidgetItem(
            totalBytes > 0 ? ChipEntry::formatCapacity(totalBytes) : QStringLiteral("0 B"));
        sizeItem->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
        m_table->setItem(r, 4, sizeItem);

        auto *statItem = new QTableWidgetItem(e.statusText);
        statItem->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
        statItem->setToolTip(e.statusText);
        m_table->setItem(r, 5, statItem);
    }

    if (prevRow >= 0 && prevRow < m_table->rowCount())
    {
        m_table->selectRow(prevRow);
    }
    m_updatingTable = false;
}

void DapMultiFirmwareDialog::revalidateAndUpdateStatus()
{
    const ThemePalette &pal = ThemeManager::instance().palette();
    QVector<DapFirmwareMerger::FirmwareSegment> activeSegs;
    int enabledCount = 0;
    int unresolvedCount = 0;
    quint64 totalBytes = 0;

    for (const FirmwareEntry &e : m_entries)
    {
        if (!e.enabled)
        {
            continue;
        }
        ++enabledCount;
        if (!e.resolved)
        {
            ++unresolvedCount;
            continue;
        }
        for (const auto &seg : e.segments)
        {
            activeSegs.push_back(seg);
            totalBytes += static_cast<quint64>(seg.data.size());
        }
    }

    if (enabledCount == 0)
    {
        m_hasOverlapOrError = true;
        m_statusLabel->setStyleSheet(QStringLiteral("color: %1;").arg(pal.textMuted.name()));
        m_statusLabel->setText(dapTr("Add and enable 2 or more firmware files (or a single file) to merge."));
    }
    else if (unresolvedCount > 0)
    {
        m_hasOverlapOrError = true;
        m_statusLabel->setStyleSheet(QStringLiteral("color: %1; font-weight: 600;").arg(pal.danger.name()));
        m_statusLabel->setText(dapTr("%1 enabled file(s) failed to load or are still parsing.")
                                   .arg(unresolvedCount));
    }
    else
    {
        const auto conflicts = DapFirmwareMerger::detectOverlaps(activeSegs);
        if (!conflicts.isEmpty())
        {
            m_hasOverlapOrError = true;
            const auto &c = conflicts.first();
            m_statusLabel->setStyleSheet(
                QStringLiteral("color: %1; font-weight: 600;").arg(pal.danger.name()));
            m_statusLabel->setText(
                dapTr("Address overlap detected (%1 conflict(s)): %2 vs %3 @ %4..%5")
                    .arg(conflicts.size())
                    .arg(c.fileA, c.fileB, formatHexAddr(c.overlapStart), formatHexAddr(c.overlapEnd)));
        }
        else
        {
            m_hasOverlapOrError = false;
            m_statusLabel->setStyleSheet(
                QStringLiteral("color: %1; font-weight: 600;").arg(pal.success.name()));
            m_statusLabel->setText(
                dapTr("Ready: %1 file(s), %2 segment(s), %3 total — no address overlap.")
                    .arg(enabledCount)
                    .arg(activeSegs.size())
                    .arg(ChipEntry::formatCapacity(totalBytes)));
        }
    }

    const bool canOutput = !m_hasOverlapOrError && !activeSegs.isEmpty();
    m_exportBtn->setEnabled(canOutput);
    m_loadPreviewBtn->setEnabled(canOutput);
    m_programBtn->setEnabled(canOutput && m_targetConnected);
}

QVector<DapFirmwareMerger::FirmwareSegment> DapMultiFirmwareDialog::collectActiveSegments() const
{
    QVector<DapFirmwareMerger::FirmwareSegment> segs;
    for (const FirmwareEntry &e : m_entries)
    {
        if (e.enabled && e.resolved)
        {
            segs.append(e.segments);
        }
    }
    return segs;
}

bool DapMultiFirmwareDialog::writeMergedOutput(const QString &outPath,
                                               bool intelHex,
                                               QString *errOut) const
{
    const auto segs = collectActiveSegments();
    return intelHex ? DapFirmwareMerger::writeMergedIntelHex(segs, outPath, errOut)
                    : DapFirmwareMerger::writeMergedSrec(segs, outPath, errOut);
}

void DapMultiFirmwareDialog::onAddFilesClicked()
{
    const QString initDir = AppConfig::instance().lastDir(QStringLiteral("dap"));
    const QStringList paths = QFileDialog::getOpenFileNames(
        this,
        dapTr("Add Firmware Files to Merge"),
        initDir,
        dapTr("Firmware Files (*.bin *.hex *.ihex *.ihx *.srec *.s19 *.s28 *.s37 *.mot *.elf *.axf *.out);;"
              "All Files (*.*)"));
    if (paths.isEmpty())
    {
        return;
    }
    AppConfig::instance().setLastDirFromFile(QStringLiteral("dap"), paths.first());
    for (const QString &p : paths)
    {
        addFileEntry(p, m_defaultBaseAddr, true, true);
    }
    refreshTable();
    revalidateAndUpdateStatus();
    saveEntries();
}

void DapMultiFirmwareDialog::onRemoveClicked()
{
    const int row = m_table->currentRow();
    if (row < 0 || row >= m_entries.size())
    {
        return;
    }
    m_entries.removeAt(row);
    refreshTable();
    revalidateAndUpdateStatus();
    saveEntries();
}

void DapMultiFirmwareDialog::onMoveUpClicked()
{
    const int row = m_table->currentRow();
    if (row <= 0 || row >= m_entries.size())
    {
        return;
    }
    m_entries.swapItemsAt(row, row - 1);
    refreshTable();
    m_table->selectRow(row - 1);
    saveEntries();
}

void DapMultiFirmwareDialog::onMoveDownClicked()
{
    const int row = m_table->currentRow();
    if (row < 0 || row + 1 >= m_entries.size())
    {
        return;
    }
    m_entries.swapItemsAt(row, row + 1);
    refreshTable();
    m_table->selectRow(row + 1);
    saveEntries();
}

void DapMultiFirmwareDialog::onTableItemChanged(QTableWidgetItem *item)
{
    if (m_updatingTable || !item)
    {
        return;
    }
    const int row = item->row();
    if (row < 0 || row >= m_entries.size())
    {
        return;
    }

    if (item->column() == 0)
    {
        m_entries[row].enabled = (item->checkState() == Qt::Checked);
        revalidateAndUpdateStatus();
        saveEntries();
    }
    else if (item->column() == 3 && m_entries[row].format == QStringLiteral("BIN"))
    {
        uint64_t parsedAddr = 0;
        if (!DapFirmwareMerger::parseAddressOrLength(item->text(), parsedAddr))
        {
            QMessageBox::warning(this, dapTr("Invalid Address"),
                                 dapTr("Invalid BIN base address (expected 0x... or decimal)."));
            refreshTable();
            return;
        }
        m_entries[row].binBaseAddr = parsedAddr;
        resolveEntry(row);
        refreshTable();
        revalidateAndUpdateStatus();
        saveEntries();
    }
}

void DapMultiFirmwareDialog::onExportMergedClicked()
{
    const QString initDir = AppConfig::instance().lastDir(QStringLiteral("dap"));
    const QString defaultFile = initDir.isEmpty()
                                    ? QStringLiteral("merged_firmware.srec")
                                    : QDir(initDir).filePath(QStringLiteral("merged_firmware.srec"));
    QString selectedFilter;
    QString outPath = QFileDialog::getSaveFileName(
        this,
        dapTr("Export Merged Firmware"),
        defaultFile,
        dapTr("Motorola S-Record (*.srec *.s19);;Intel HEX (*.hex);;All Files (*.*)"),
        &selectedFilter);
    if (outPath.isEmpty())
    {
        return;
    }
    if (QFileInfo(outPath).suffix().isEmpty())
    {
        outPath += selectedFilter.contains(QStringLiteral("*.hex")) ? QStringLiteral(".hex")
                                                                   : QStringLiteral(".srec");
    }
    AppConfig::instance().setLastDirFromFile(QStringLiteral("dap"), outPath);

    const bool useHex = QFileInfo(outPath).suffix().compare(QStringLiteral("hex"), Qt::CaseInsensitive) == 0 ||
                        QFileInfo(outPath).suffix().compare(QStringLiteral("ihex"), Qt::CaseInsensitive) == 0;
    QString err;
    if (!writeMergedOutput(outPath, useHex, &err))
    {
        QMessageBox::warning(this, dapTr("Export Failed"), err);
        return;
    }
    QMessageBox::information(this, dapTr("Export Complete"),
                             dapTr("Merged firmware saved to:\n%1").arg(outPath));
}

void DapMultiFirmwareDialog::onLoadPreviewClicked()
{
    QString err;
    if (!writeMergedOutput(m_mergedOutputPath, false, &err))
    {
        QMessageBox::warning(this, dapTr("Merge Failed"), err);
        return;
    }
    m_resultAction = ResultAction::LoadPreview;
    accept();
}

void DapMultiFirmwareDialog::onProgramMergedClicked()
{
    QString err;
    if (!writeMergedOutput(m_mergedOutputPath, false, &err))
    {
        QMessageBox::warning(this, dapTr("Merge Failed"), err);
        return;
    }
    m_resultAction = ResultAction::ProgramMerged;
    accept();
}

} // namespace CherryLink
