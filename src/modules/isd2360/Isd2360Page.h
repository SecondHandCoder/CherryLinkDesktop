#pragma once

#include "core/DeviceManager.h"
#include "core/HardwareTypes.h"
#include "modules/isd2360/Isd2360Image.h"

#include <QByteArray>
#include <QWidget>

class QAction;
class QCheckBox;
class QComboBox;
class QDragEnterEvent;
class QDropEvent;
class QEvent;
class QFrame;
class QLabel;
class QLineEdit;
class QListWidget;
class QMenu;
class QPlainTextEdit;
class QProgressBar;
class QPushButton;
class QSpinBox;
class QTabWidget;
class QTableWidget;

namespace CherryLink
{

class PinoutDiagramWidget;

class Isd2360Page final : public QWidget
{
    Q_OBJECT

public:
    explicit Isd2360Page(QWidget *parent = nullptr);
    ~Isd2360Page() override;

protected:
    void changeEvent(QEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;

private slots:
    void onDeviceStateChanged(CherryLink::DeviceState state, CherryLink::PinoutMode mode);
    void onOperationLockedChanged(bool locked);

    void onNewProjectClicked();
    void onOpenProjectClicked();
    void onSaveProjectClicked();
    void onHidePageClicked();

    void onAddWavClicked();
    void onRemoveVpClicked();
    void onMoveVpUpClicked();
    void onMoveVpDownClicked();
    void onPreviewRawClicked();
    void onPreviewDecodedClicked();
    void onStopAudioClicked();
    void onNormalizeVpClicked();
    void onTrimSilenceVpClicked();
    void onBatchAudioProcess(bool doTrim, bool doNormalize);

    void onAddVmClicked();
    void onRemoveVmClicked();
    void onVmSelectionChanged();
    void onAddVmStepClicked();
    void onRemoveVmStepClicked();
    void onMoveVmStepUpClicked();
    void onMoveVmStepDownClicked();

    void onBuildImageClicked();
    void onImportMemClicked();
    void onExportMemClicked();
    void onExportBinClicked();
    void onExportHeaderClicked();

    void onIdentifyClicked();
    void onEraseClicked();
    void onProgramClicked();
    void onVerifyClicked();
    void onReadbackClicked();
    void onAbortClicked();

    void onCtrlActionClicked(CherryLink::IsdControlAction action);
    void onReadCfgClicked();
    void onWriteCfgClicked();

    void onIsdProgress(quint32 done, quint32 total, const QString &stage);
    void onIsdIdentifyFinished(bool ok, const CherryLink::ProgrammerProtocol::IsdChipId &id,
                               const QString &message);
    void onIsdEraseFinished(bool ok, const QString &message);
    void onIsdWriteFinished(bool ok, quint32 crc32, const QString &message);
    void onIsdReadFinished(bool ok, const QByteArray &data, quint32 crc32,
                           const QString &message);
    void onIsdVerifyFinished(bool ok, quint32 hostCrc, quint32 chipCrc, const QString &message);
    void onIsdControlFinished(bool ok, const QString &summary, const QByteArray &rxData);

private:
    void setupUi();
    void retranslateUi();
    void refreshVpTable();
    void refreshVmList();
    void refreshVmStepsTable();
    void updateVmCompiledPreview();
    void updateImageStats();
    void updateActionStates();
    void appendLog(const QString &line);

    bool addWavFiles(const QStringList &paths);
    bool importImageFile(const QString &path);
    bool processVpItemAudio(int index, bool doTrim, bool doNormalize,
                            double *gainDbOut = nullptr, int *trimmedMsOut = nullptr);
    void playWavBuffer(const QVector<int16_t> &pcm, uint32_t sampleRate);
    IsdProgOptions collectProgOptions() const;
    bool ensureBuiltImage(bool rebuildAlways = true);

    IsdProject m_project;
    IsdBuiltImage m_builtImage;
    bool m_hasBuiltImage = false;
    bool m_isdBusy = false;
    bool m_chipIdentified = false;
    bool m_deviceIdle = false;
    bool m_externalLocked = false;
    bool m_updatingVpTable = false;
    bool m_restoringConfig = false;
    QString m_projectPath;
    QByteArray m_activePreviewWav;

    // Header
    QLabel *m_titleLabel = nullptr;
    QLabel *m_subtitleLabel = nullptr;
    QPushButton *m_newProjBtn = nullptr;
    QPushButton *m_openProjBtn = nullptr;
    QPushButton *m_saveProjBtn = nullptr;
    QPushButton *m_hidePageBtn = nullptr;

    // Top options / chip bar
    QFrame *m_optsCard = nullptr;
    QLabel *m_spiClkLabel = nullptr;
    QComboBox *m_spiClkCombo = nullptr;
    QLabel *m_flowModeLabel = nullptr;
    QComboBox *m_flowModeCombo = nullptr;
    QLabel *m_byteDelayLabel = nullptr;
    QSpinBox *m_byteDelaySpin = nullptr;
    QLabel *m_capLabel = nullptr;
    QComboBox *m_capCombo = nullptr;
    QLabel *m_chipIdLabel = nullptr;

    // Tabs
    QTabWidget *m_tabs = nullptr;

    // Tab 1: Voice Prompts
    QWidget *m_vpTab = nullptr;
    QPushButton *m_addWavBtn = nullptr;
    QPushButton *m_removeVpBtn = nullptr;
    QPushButton *m_vpUpBtn = nullptr;
    QPushButton *m_vpDownBtn = nullptr;
    QPushButton *m_playRawBtn = nullptr;
    QPushButton *m_playDecBtn = nullptr;
    QPushButton *m_stopAudioBtn = nullptr;
    QPushButton *m_normalizeVpBtn = nullptr;
    QPushButton *m_trimSilenceVpBtn = nullptr;
    QPushButton *m_batchAudioBtn = nullptr;
    QMenu *m_batchAudioMenu = nullptr;
    QAction *m_batchTrimAct = nullptr;
    QAction *m_batchNormAct = nullptr;
    QAction *m_batchBothAct = nullptr;
    QTableWidget *m_vpTable = nullptr;

    // Tab 2: Voice Macros
    QWidget *m_vmTab = nullptr;
    QListWidget *m_vmList = nullptr;
    QPushButton *m_addVmBtn = nullptr;
    QPushButton *m_removeVmBtn = nullptr;
    QPushButton *m_addStepBtn = nullptr;
    QPushButton *m_removeStepBtn = nullptr;
    QPushButton *m_stepUpBtn = nullptr;
    QPushButton *m_stepDownBtn = nullptr;
    QTableWidget *m_stepTable = nullptr;
    QLabel *m_vmHexTitleLabel = nullptr;
    QLineEdit *m_vmHexEdit = nullptr;

    // Tab 3: Image & Program
    QWidget *m_progTab = nullptr;
    QLabel *m_mpCfgLabel = nullptr;
    QLineEdit *m_mpCfgEdit = nullptr;
    QLabel *m_pmpLabel = nullptr;
    QLineEdit *m_pmpEdit = nullptr;
    QPushButton *m_buildBtn = nullptr;
    QPushButton *m_importMemBtn = nullptr;
    QPushButton *m_exportMemBtn = nullptr;
    QPushButton *m_exportBinBtn = nullptr;
    QPushButton *m_exportHBtn = nullptr;
    QLabel *m_capUsageLabel = nullptr;
    QProgressBar *m_capBar = nullptr;

    QCheckBox *m_eraseBeforeWriteChk = nullptr;
    QCheckBox *m_verifyAfterWriteChk = nullptr;
    QPushButton *m_identifyBtn = nullptr;
    QPushButton *m_eraseBtn = nullptr;
    QPushButton *m_programBtn = nullptr;
    QPushButton *m_verifyBtn = nullptr;
    QPushButton *m_readbackBtn = nullptr;
    QPushButton *m_abortBtn = nullptr;

    // Live control inside Tab 3
    QFrame *m_liveCard = nullptr;
    QPushButton *m_pwrUpBtn = nullptr;
    QPushButton *m_pwrDnBtn = nullptr;
    QPushButton *m_resetBtn = nullptr;
    QPushButton *m_stopCmdBtn = nullptr;
    QPushButton *m_statusBtn = nullptr;
    QSpinBox *m_liveIdxSpin = nullptr;
    QPushButton *m_playVpCmdBtn = nullptr;
    QPushButton *m_exeVmCmdBtn = nullptr;
    QComboBox *m_regAddrCombo = nullptr;
    QLineEdit *m_regValEdit = nullptr;
    QPushButton *m_rdCfgBtn = nullptr;
    QPushButton *m_wrCfgBtn = nullptr;

    // Progress & log footer
    QProgressBar *m_progBar = nullptr;
    QLabel *m_progStageLabel = nullptr;
    QPlainTextEdit *m_logView = nullptr;

    // Right pinout
    PinoutDiagramWidget *m_pinoutWidget = nullptr;
};

} // namespace CherryLink
