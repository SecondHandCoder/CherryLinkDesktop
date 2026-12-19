#pragma once

#include "modules/flash/ChipDatabase.h"
#include "modules/flash/HexDocument.h"

#include <QVector>
#include <QWidget>
#include <memory>

class QCheckBox;
class QComboBox;
class QFrame;
class QGroupBox;
class QLabel;
class QLineEdit;
class QMenu;
class QProgressBar;
class QPushButton;

namespace CherryLink
{
class HexEditorWidget;
class PinoutDiagramWidget;

/**
 * @brief 模块 3：SPI Flash / EEPROM 烧写页面（接入芯片库、0x82 全协议栈与 32MB+ 虚拟滚动 Hex 编辑器）
 */
class FlashPage final : public QWidget
{
    Q_OBJECT

public:
    explicit FlashPage(QWidget *parent = nullptr);

    void setLocked(bool locked);

protected:
    void changeEvent(QEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private slots:
    void onBusTypeChanged();
    void onVendorFilterChanged();
    void onChipFilterChanged();
    void onModelChanged(int index);
    void onIdentifyClicked();
    void onStatusRegClicked();
    void onSecurityClicked();
    void onBusDebugClicked();
    void onDiffClicked();
    void onLoadFileClicked();
    void onSaveFileClicked();
    void onReadClicked();
    void onEraseClicked();
    void onWriteClicked();
    void onVerifyClicked();
    void onBlankCheckClicked();
    void onI2cFullRangeToggled(bool fullRange);
    void onI2cReadAllClicked();
    void onI2cWriteAllClicked();
    void onAbortClicked();
    void onGotoClicked();
    void onFindClicked();
    void onFillBlankClicked();
    void onEditModeToggled(bool enabled);
    void onFillSelectionClicked(uint32_t startOffset, uint32_t endOffset);
    void onDiscardEditsClicked();
    void rebuildRecentMenu();

private:
    void retranslateUi();
    void restoreConfigState();
    void rebuildClockList(PinoutMode mode);
    void rebuildVendorList(PinoutMode mode);
    void rebuildModelList();
    void loadBufferFromFile(const QString &path);
    void updateI2cRangeControls();
    bool parseI2cRange(const ChipEntry &chip, uint32_t &startOut, uint32_t &lenOut,
                       QString &errOut) const;
    QByteArray extractTargetSlice(uint32_t startAddr, uint32_t len, bool isVerify,
                                  QString &errOut) const;
    ChipEntry currentChip() const;
    quint32 currentClockHz() const;
    void setOperationBusy(bool busy);
    void updateHexStatusBar(uint32_t offset, uint8_t value, bool modified);
    void recomputeDocChecksums();
    void updateStatsText(double speedKBps, double elapsedSec, const QString &stageText = QString());

    ChipDatabase m_db;
    QVector<ChipEntry> m_detectedChips;
    QVector<ChipEntry> m_currentChips;
    std::unique_ptr<HexDocument> m_doc;
    bool m_flashOpRunning = false;
    bool m_globalLocked = false;
    bool m_hasLoadedData = false;
    bool m_restoringConfig = false;
    uint32_t m_bufferBaseAddr = 0U;
    uint32_t m_pendingReadBaseAddr = 0U;
    uint32_t m_cachedDocCrc32 = 0U;
    uint32_t m_cachedDocSum32 = 0U;
    QByteArray m_lastChipReadData;
    uint32_t m_lastChipReadBaseAddr = 0U;

    QLabel *m_titleLabel = nullptr;
    QLabel *m_subtitleLabel = nullptr;

    QGroupBox *m_chipGroup = nullptr;
    QLabel *m_busLabel = nullptr;
    QComboBox *m_busCombo = nullptr;
    QLabel *m_clockLabel = nullptr;
    QComboBox *m_clockCombo = nullptr;
    QLabel *m_vendorLabel = nullptr;
    QComboBox *m_vendorCombo = nullptr;
    QLineEdit *m_chipFilterEdit = nullptr;
    QLabel *m_modelLabel = nullptr;
    QComboBox *m_modelCombo = nullptr;
    QPushButton *m_busDebugBtn = nullptr;
    QPushButton *m_securityBtn = nullptr;
    QPushButton *m_statusRegBtn = nullptr;
    QPushButton *m_jedecBtn = nullptr;

    QFrame *m_i2cBanner = nullptr;
    QLabel *m_i2cBannerText = nullptr;

    QFrame *m_i2cRangeBar = nullptr;
    QCheckBox *m_i2cFullRangeCheck = nullptr;
    QLabel *m_i2cAddrLabel = nullptr;
    QLineEdit *m_i2cAddrEdit = nullptr;
    QLabel *m_i2cStartAddrLabel = nullptr;
    QLineEdit *m_i2cStartAddrEdit = nullptr;
    QLabel *m_i2cLengthLabel = nullptr;
    QLineEdit *m_i2cLengthEdit = nullptr;
    QPushButton *m_i2cReadAllBtn = nullptr;
    QPushButton *m_i2cWriteAllBtn = nullptr;

    QFrame *m_editorCard = nullptr;
    QPushButton *m_loadBtn = nullptr;
    QPushButton *m_recentBtn = nullptr;
    QMenu *m_recentMenu = nullptr;
    QPushButton *m_saveBtn = nullptr;
    QPushButton *m_readBtn = nullptr;
    QPushButton *m_eraseBtn = nullptr;
    QPushButton *m_writeBtn = nullptr;
    QPushButton *m_verifyBtn = nullptr;
    QPushButton *m_blankBtn = nullptr;
    QPushButton *m_abortBtn = nullptr;
    QCheckBox *m_autoEraseVerifyCheck = nullptr;

    // Editor toolbar
    QPushButton *m_editModeBtn = nullptr;
    QLineEdit *m_gotoEdit = nullptr;
    QPushButton *m_gotoBtn = nullptr;
    QLineEdit *m_findEdit = nullptr;
    QCheckBox *m_findHexCheck = nullptr;
    QPushButton *m_findBtn = nullptr;
    QPushButton *m_undoBtn = nullptr;
    QPushButton *m_redoBtn = nullptr;
    QPushButton *m_fillSelBtn = nullptr;
    QPushButton *m_discardEditsBtn = nullptr;
    QPushButton *m_fillBtn = nullptr;
    QPushButton *m_diffBtn = nullptr;

    QProgressBar *m_progressBar = nullptr;
    QLabel *m_statsLabel = nullptr;

    QFrame *m_hexFrame = nullptr;
    HexEditorWidget *m_hexEditor = nullptr;
    QLabel *m_hexInfoLabel = nullptr;
    QLabel *m_opResultLabel = nullptr;

    PinoutDiagramWidget *m_pinoutWidget = nullptr;
};

} // namespace CherryLink
