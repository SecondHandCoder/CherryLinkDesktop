#pragma once

#include "modules/flash/ChipDatabase.h"

#include <QByteArray>
#include <QDialog>
#include <QVector>
#include <functional>

class QComboBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QTableWidget;
class QWidget;

namespace CherryLink
{

/**
 * @brief 缓冲区与芯片回读 / 外部文件的逐字节差异对比窗口
 */
class FlashDiffDialog final : public QDialog
{
    Q_OBJECT

public:
    FlashDiffDialog(const QByteArray &bufA,
                    uint32_t baseAddrA,
                    const QByteArray &lastChipRead,
                    uint32_t lastChipBase,
                    std::function<void(uint32_t)> jumpCallback,
                    QWidget *parent = nullptr);

private:
    void runComparison();

    QByteArray m_bufA;
    uint32_t m_baseA = 0U;
    QByteArray m_lastChipRead;
    uint32_t m_lastChipBase = 0U;
    QByteArray m_bufB;
    uint32_t m_baseB = 0U;
    QString m_sourceBName;
    std::function<void(uint32_t)> m_jumpCallback;

    QLabel *m_summaryLabel = nullptr;
    QPushButton *m_loadFileBtn = nullptr;
    QPushButton *m_useChipBtn = nullptr;
    QPushButton *m_jumpBtn = nullptr;
    QTableWidget *m_table = nullptr;
};

/**
 * @brief SPI Flash 64-bit UID (0x4B) 与 Security Registers 1..3 (0x48/0x44/0x42) 读写弹窗
 */
class FlashSecurityDialog final : public QDialog
{
    Q_OBJECT

public:
    FlashSecurityDialog(const ChipEntry &chip, quint32 clkHz, QWidget *parent = nullptr);

private:
    void setBusy(bool busy, const QString &statusText = QString());
    void displayCurrentReg();
    bool parseEditorHex(QByteArray &outBytes, QString &errOut) const;

    ChipEntry m_chip;
    quint32 m_clkHz = 9000000U;
    QByteArray m_uid;
    QVector<QByteArray> m_regs;
    bool m_hasRead = false;

    QLineEdit *m_uidEdit = nullptr;
    QPushButton *m_copyUidBtn = nullptr;
    QComboBox *m_regCombo = nullptr;
    QPushButton *m_loadBinBtn = nullptr;
    QPushButton *m_saveBinBtn = nullptr;
    QPlainTextEdit *m_hexEdit = nullptr;
    QLabel *m_statusLabel = nullptr;
    QPushButton *m_readBtn = nullptr;
    QPushButton *m_eraseBtn = nullptr;
    QPushButton *m_progBtn = nullptr;
    QPushButton *m_closeBtn = nullptr;
};

} // namespace CherryLink
