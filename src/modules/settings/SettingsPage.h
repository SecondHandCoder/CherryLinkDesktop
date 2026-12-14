#pragma once

#include <QWidget>

class QComboBox;
class QGroupBox;
class QHideEvent;
class QLabel;
class QLineEdit;
class QPushButton;
class QTimer;

namespace CherryLink
{

/**
 * @brief 系统设置页面（主题/语言/串口窗口形态/GitHub 代理/Win7 驱动与 Linux udev）
 */
class SettingsPage final : public QWidget
{
    Q_OBJECT

public:
    explicit SettingsPage(QWidget *parent = nullptr);

protected:
    void changeEvent(QEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void retranslateUi();
    void syncFromConfig();

    int m_titleTapCount = 0;
    QTimer *m_titleTapTimer = nullptr;

    QLabel *m_titleLabel = nullptr;
    QLabel *m_subtitleLabel = nullptr;

    QGroupBox *m_uiGroup = nullptr;
    QLabel *m_themeLabel = nullptr;
    QComboBox *m_themeCombo = nullptr;
    QLabel *m_langLabel = nullptr;
    QComboBox *m_langCombo = nullptr;
    QLabel *m_serialModeLabel = nullptr;
    QComboBox *m_serialModeCombo = nullptr;

    QGroupBox *m_netGroup = nullptr;
    QLabel *m_repoLabel = nullptr;
    QLineEdit *m_repoEdit = nullptr;
    QLabel *m_desktopRepoLabel = nullptr;
    QLineEdit *m_desktopRepoEdit = nullptr;
    QLabel *m_mirrorLabel = nullptr;
    QLineEdit *m_mirrorEdit = nullptr;
    QLabel *m_proxyLabel = nullptr;
    QLineEdit *m_proxyEdit = nullptr;
    QPushButton *m_saveNetBtn = nullptr;

    QGroupBox *m_winDriverGroup = nullptr;
    QLabel *m_winOsLabel = nullptr;
    QLabel *m_winDriverDescLabel = nullptr;
    QLabel *m_winDriverStatusLabel = nullptr;
    QPushButton *m_installWinDriversBtn = nullptr;
    QPushButton *m_openWinDriversBtn = nullptr;

    QGroupBox *m_linuxGroup = nullptr;
    QLabel *m_linuxDescLabel = nullptr;
    QLineEdit *m_udevCmdEdit = nullptr;
    QPushButton *m_copyUdevBtn = nullptr;
};

} // namespace CherryLink
