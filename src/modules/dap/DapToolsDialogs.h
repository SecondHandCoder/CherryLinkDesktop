#pragma once

#include "modules/dap/DapFirmwareMerger.h"

#include <QDialog>
#include <QVector>
#include <cstdint>

class QCheckBox;
class QComboBox;
class QDragEnterEvent;
class QDropEvent;
class QLabel;
class QLineEdit;
class QPushButton;
class QTableWidget;
class QTableWidgetItem;

namespace CherryLink
{
class DapSidecarClient;

/**
 * @brief DAP 任意地址 + 长度读取配置弹窗（支持 Flash / DFlash / RAM 读取与导出）
 */
class DapReadMemoryDialog final : public QDialog
{
    Q_OBJECT

public:
    DapReadMemoryDialog(uint64_t flashStart,
                        uint64_t flashSize,
                        uint64_t ramStart,
                        uint64_t ramSize,
                        uint64_t initialAddr,
                        QWidget *parent = nullptr);

    uint64_t readAddress() const { return m_readAddress; }
    uint64_t readLengthBytes() const { return m_readLengthBytes; }
    bool exportAfterRead() const;

private slots:
    void onAcceptClicked();

private:
    uint64_t m_flashStart = 0x08000000ULL;
    uint64_t m_flashSize = 0ULL;
    uint64_t m_ramStart = 0x20000000ULL;
    uint64_t m_ramSize = 0ULL;
    uint64_t m_readAddress = 0x08000000ULL;
    uint64_t m_readLengthBytes = 65536ULL;

    QLineEdit *m_addrEdit = nullptr;
    QLineEdit *m_lenEdit = nullptr;
    QComboBox *m_unitCombo = nullptr;
    QCheckBox *m_exportCheck = nullptr;
    QLabel *m_errorLabel = nullptr;
};

/**
 * @brief DAP 多固件合并烧录管理弹窗（支持 BIN/HEX/SREC/ELF 多文件合并、地址重叠校验与一键烧写）
 */
class DapMultiFirmwareDialog final : public QDialog
{
    Q_OBJECT

public:
    enum class ResultAction
    {
        None = 0,
        LoadPreview,
        ProgramMerged
    };

    DapMultiFirmwareDialog(DapSidecarClient *sidecar,
                           uint64_t defaultBaseAddr,
                           bool targetConnected,
                           const QString &mergedOutputPath,
                           QWidget *parent = nullptr);

    ResultAction resultAction() const { return m_resultAction; }
    QString mergedFilePath() const { return m_mergedOutputPath; }

protected:
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;

private slots:
    void onAddFilesClicked();
    void onRemoveClicked();
    void onMoveUpClicked();
    void onMoveDownClicked();
    void onTableItemChanged(QTableWidgetItem *item);
    void onExportMergedClicked();
    void onLoadPreviewClicked();
    void onProgramMergedClicked();

private:
    struct FirmwareEntry
    {
        QString filePath;
        QString format;
        uint64_t binBaseAddr = 0x08000000ULL;
        bool enabled = true;
        bool resolved = false;
        QString statusText;
        QVector<DapFirmwareMerger::FirmwareSegment> segments;
    };

    void restoreEntries();
    void saveEntries() const;
    void addFileEntry(const QString &path, uint64_t binBase, bool enabled, bool suppressRefresh = false);
    void resolveEntry(int row);
    void refreshTable();
    void revalidateAndUpdateStatus();
    QVector<DapFirmwareMerger::FirmwareSegment> collectActiveSegments() const;
    bool writeMergedOutput(const QString &outPath, bool intelHex, QString *errOut) const;

    DapSidecarClient *m_sidecar = nullptr;
    uint64_t m_defaultBaseAddr = 0x08000000ULL;
    bool m_targetConnected = false;
    QString m_mergedOutputPath;
    ResultAction m_resultAction = ResultAction::None;

    QVector<FirmwareEntry> m_entries;
    bool m_updatingTable = false;
    bool m_hasOverlapOrError = false;

    QTableWidget *m_table = nullptr;
    QLabel *m_statusLabel = nullptr;
    QPushButton *m_addBtn = nullptr;
    QPushButton *m_removeBtn = nullptr;
    QPushButton *m_upBtn = nullptr;
    QPushButton *m_downBtn = nullptr;
    QPushButton *m_exportBtn = nullptr;
    QPushButton *m_loadPreviewBtn = nullptr;
    QPushButton *m_programBtn = nullptr;
    QPushButton *m_closeBtn = nullptr;
};

} // namespace CherryLink
