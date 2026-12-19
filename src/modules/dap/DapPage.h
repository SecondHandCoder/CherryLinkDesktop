#pragma once

#include <QJsonObject>
#include <QVector>
#include <QWidget>
#include <cstdint>
#include <memory>

class QCheckBox;
class QComboBox;
class QFrame;
class QGroupBox;
class QLabel;
class QLineEdit;
class QMenu;
class QPlainTextEdit;
class QProgressBar;
class QPushButton;
class QSplitter;
class QTimer;

namespace CherryLink
{
class DapSidecarClient;
class HexDocument;
class HexEditorWidget;
class PinoutDiagramWidget;

/**
 * @brief 模块 1：CMSIS-DAP 烧写器页面（J-Flash 风格双数据窗 + Rust probe-rs Sidecar + Keil/IAR 算法）
 */
class DapPage final : public QWidget
{
    Q_OBJECT

public:
    explicit DapPage(QWidget *parent = nullptr);
    ~DapPage() override;

    void setLocked(bool locked);
    void shutdownSidecar();

protected:
    void changeEvent(QEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private slots:
    void updatePinoutFromSelection();
    void queryTargets(const QString &query);
    void onTargetComboChanged(int index);
    void onConnectClicked();
    void onDisconnectClicked();
    void onImportKeilClicked();
    void onImportIarClicked();
    void onImportJflashClicked();
    void onBrowseFirmwareClicked();
    void onFullEraseClicked();
    void onSectorEraseClicked();
    void onProgramClicked();
    void onVerifyClicked();
    void onReadFlashClicked();
    void onSaveReadoutClicked();
    void onResetRunClicked();
    void onMultiFirmwareClicked();
    void rebuildRecentMenu();

private:
    struct TargetItem
    {
        QString name;
        QString vendor;
        QString source;
        uint64_t flashStart = 0x08000000ULL;
        uint64_t flashSize = 0ULL;
        uint64_t ramStart = 0x20000000ULL;
        uint64_t ramSize = 0ULL;
        QStringList algorithms;
    };

    void retranslateUi();
    void updateControlStates();
    void startSidecarConnect();
    void setDapOperationBusy(bool busy);
    void loadFirmwareFile(const QString &path);
    void loadFirmwarePreview(const QString &path);
    void loadChipDumpFile(const QString &filePath, uint64_t baseAddr, const QString &tag);
    void appendLogLine(const QString &msg, bool isError = false);
    void setStatusText(const QString &text, bool isError = false);
    quint32 selectedSpeedKhz() const;
    QString selectedResetModeKey() const;
    QString selectedTargetName() const;
    QString storageDirPath() const;
    QString tempWorkFile(const QString &name) const;
    QJsonObject baseParamsWithStorage() const;

    DapSidecarClient *m_sidecar = nullptr;
    QTimer *m_searchDebounce = nullptr;
    QVector<TargetItem> m_targets;
    std::unique_ptr<HexDocument> m_fileDoc;
    std::unique_ptr<HexDocument> m_chipDoc;

    bool m_globalLocked = false;
    bool m_dapOpRunning = false;
    bool m_pendingConnect = false;
    bool m_targetConnected = false;
    bool m_restoringConfig = false;
    QString m_pendingRestoreTarget;
    QString m_connectedTargetName;
    uint64_t m_connectedFlashStart = 0x08000000ULL;
    uint64_t m_connectedFlashSize = 0ULL;
    uint64_t m_fileBaseAddr = 0x08000000ULL;
    uint64_t m_chipBaseAddr = 0x08000000ULL;

    QLabel *m_titleLabel = nullptr;
    QLabel *m_subtitleLabel = nullptr;

    QGroupBox *m_connGroup = nullptr;
    QLabel *m_ifaceLabel = nullptr;
    QComboBox *m_ifaceCombo = nullptr;
    QLabel *m_clockLabel = nullptr;
    QComboBox *m_clockCombo = nullptr;
    QLabel *m_resetLabel = nullptr;
    QComboBox *m_resetCombo = nullptr;
    QPushButton *m_connectBtn = nullptr;
    QPushButton *m_disconnectBtn = nullptr;

    QGroupBox *m_chipGroup = nullptr;
    QLineEdit *m_chipSearchEdit = nullptr;
    QComboBox *m_chipCombo = nullptr;
    QPushButton *m_importPackBtn = nullptr;
    QPushButton *m_importIarBtn = nullptr;
    QPushButton *m_importJflashBtn = nullptr;
    QLabel *m_chipSummaryLabel = nullptr;

    QGroupBox *m_opsGroup = nullptr;
    QLineEdit *m_fwPathEdit = nullptr;
    QPushButton *m_browseFwBtn = nullptr;
    QPushButton *m_recentFwBtn = nullptr;
    QMenu *m_recentFwMenu = nullptr;
    QLabel *m_baseAddrLabel = nullptr;
    QLineEdit *m_baseAddrEdit = nullptr;
    QLabel *m_eraseModeLabel = nullptr;
    QComboBox *m_eraseModeCombo = nullptr;
    QCheckBox *m_verifyAfterCheck = nullptr;
    QCheckBox *m_resetAfterCheck = nullptr;
    QPushButton *m_fullEraseBtn = nullptr;
    QPushButton *m_sectorEraseBtn = nullptr;
    QPushButton *m_programBtn = nullptr;
    QPushButton *m_verifyBtn = nullptr;
    QPushButton *m_readBtn = nullptr;
    QPushButton *m_resetRunBtn = nullptr;
    QPushButton *m_multiFwBtn = nullptr;
    QProgressBar *m_progressBar = nullptr;
    QLabel *m_statusLabel = nullptr;

    QSplitter *m_mainVertSplitter = nullptr;
    QSplitter *m_dataSplitter = nullptr;
    QFrame *m_filePane = nullptr;
    QLabel *m_filePaneTitle = nullptr;
    QLabel *m_filePaneMeta = nullptr;
    HexEditorWidget *m_fileHexView = nullptr;
    QLabel *m_chipPaneTitle = nullptr;
    QLabel *m_chipPaneMeta = nullptr;
    QPushButton *m_saveReadoutBtn = nullptr;
    HexEditorWidget *m_chipHexView = nullptr;
    QPlainTextEdit *m_logEdit = nullptr;

    PinoutDiagramWidget *m_pinoutWidget = nullptr;
};

} // namespace CherryLink
