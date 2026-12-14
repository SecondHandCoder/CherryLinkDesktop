#pragma once

#include "core/HardwareTypes.h"

#include <QMainWindow>
#include <QPoint>

class QButtonGroup;
class QFrame;
class QLabel;
class QPushButton;
class QStackedWidget;
class QVBoxLayout;

#if CHERRYLINK_HAS_QWINDOWKIT
namespace QWK
{
class WidgetWindowAgent;
}
#endif

namespace CherryLink
{
class DapPage;
class FlashPage;
class Isd2360Page;
class SerialPanel;
class SettingsPage;
class TitleBar;
class UpgradePage;

/**
 * @brief 主应用窗口（集成 QWindowKit 原生无边框、5 页独立导航、及串口独立页/独立浮窗双形态）
 */
class MainWindow final : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;

    void setModeSwitchLocked(bool locked);

protected:
    void changeEvent(QEvent *event) override;
    void closeEvent(QCloseEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    enum NavIndex
    {
        NavDap = 0,
        NavFlash = 1,
        NavSerial = 2,
        NavUpgrade = 3,
        NavSettings = 4,
        NavIsd2360 = 5
    };

    void setupFramelessWindow();
    void setupContentLayout();
    void applySerialFloating(bool floating);
    void applyIsd2360Visible(bool visible, bool switchToPage = false);
    void ensurePopoutWindow();
    void retranslateUi();
    void refreshNavIcons();

#if CHERRYLINK_HAS_QWINDOWKIT
    QWK::WidgetWindowAgent *m_windowAgent = nullptr;
#endif
    bool m_fallbackDragActive = false;
    QPoint m_fallbackDragOffset;

    TitleBar *m_titleBar = nullptr;
    QFrame *m_sideNav = nullptr;
    QLabel *m_navHeaderLabel = nullptr;
    QButtonGroup *m_navGroup = nullptr;
    QPushButton *m_navDapBtn = nullptr;
    QPushButton *m_navFlashBtn = nullptr;
    QPushButton *m_navSerialBtn = nullptr;
    QPushButton *m_navUpgradeBtn = nullptr;
    QPushButton *m_navSettingsBtn = nullptr;
    QPushButton *m_navIsdBtn = nullptr;
    QLabel *m_lockNoticeLabel = nullptr;

    QStackedWidget *m_pageStack = nullptr;
    DapPage *m_dapPage = nullptr;
    FlashPage *m_flashPage = nullptr;
    QWidget *m_serialPageContainer = nullptr;
    QVBoxLayout *m_serialPageLayout = nullptr;
    QFrame *m_serialDetachedCard = nullptr;
    QLabel *m_detachedTitleLabel = nullptr;
    QLabel *m_detachedDescLabel = nullptr;
    QPushButton *m_focusSerialWinBtn = nullptr;
    QPushButton *m_dockSerialBackBtn = nullptr;

    QWidget *m_serialPopoutWindow = nullptr;
    QVBoxLayout *m_serialPopoutLayout = nullptr;
    SerialPanel *m_serialPanel = nullptr;

    UpgradePage *m_upgradePage = nullptr;
    SettingsPage *m_settingsPage = nullptr;
    Isd2360Page *m_isdPage = nullptr;

    QFrame *m_permBanner = nullptr;
    QLabel *m_permBannerLabel = nullptr;
    QPushButton *m_permCopyBtn = nullptr;
    QPushButton *m_permDismissBtn = nullptr;
};

} // namespace CherryLink
