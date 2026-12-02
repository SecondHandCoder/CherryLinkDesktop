#pragma once

#include "core/HardwareTypes.h"

#include <QWidget>

class QLabel;
class QPushButton;

namespace CherryLink
{
class CaptionButton;
class StatusBadge;

/**
 * @brief 自定义无边框扁平标题栏（36px 高度，集成连接状态、模式标签、独立串口窗开关、语言/主题切换与窗口控制）
 */
class TitleBar final : public QWidget
{
    Q_OBJECT

public:
    explicit TitleBar(QWidget *parent = nullptr);

    void setDeviceState(DeviceState state, PinoutMode pinMode = PinoutMode::Idle);
    void setDeviceTooltipInfo(const QString &serial, const QString &fwVersion);
    void setMaximizedState(bool maximized);
    void setSerialFloating(bool floating);

    QPushButton *minimizeButton() const;
    QPushButton *maximizeButton() const;
    QPushButton *closeButton() const;
    QList<QWidget *> interactiveWidgets() const;

signals:
    void serialPopoutToggleRequested();
    void languageToggleRequested();
    void themeToggleRequested();
    void minimizeRequested();
    void maximizeToggleRequested();
    void closeRequested();

protected:
    void changeEvent(QEvent *event) override;

private:
    void retranslateUi();
    void refreshIcons();
    void updateStatusDisplay();

    DeviceState m_deviceState = DeviceState::Disconnected;
    PinoutMode m_pinMode = PinoutMode::Idle;
    bool m_isMaximized = false;

    QLabel *m_logoLabel = nullptr;
    QLabel *m_appNameLabel = nullptr;
    StatusBadge *m_connBadge = nullptr;
    QLabel *m_modeTagLabel = nullptr;

    QPushButton *m_serialPopoutBtn = nullptr;
    QPushButton *m_langBtn = nullptr;
    QPushButton *m_themeBtn = nullptr;
    CaptionButton *m_minBtn = nullptr;
    CaptionButton *m_maxBtn = nullptr;
    CaptionButton *m_closeBtn = nullptr;
};

} // namespace CherryLink
