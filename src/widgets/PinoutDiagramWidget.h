#pragma once

#include "core/HardwareTypes.h"

#include <QFrame>

class QLabel;

namespace CherryLink
{

/**
 * @brief CN1 (MTB10-12R) 12-Pin 复用引脚 SVG 矢量图控件（随模式与主题动态重绘）
 */
class PinoutDiagramWidget final : public QFrame
{
    Q_OBJECT

public:
    explicit PinoutDiagramWidget(QWidget *parent = nullptr);

    void setMode(PinoutMode mode);
    PinoutMode mode() const { return m_mode; }

protected:
    void changeEvent(QEvent *event) override;

private:
    void retranslateUi();
    void rebuildSvg();

    class SvgCanvas;

    PinoutMode m_mode = PinoutMode::Idle;
    QLabel *m_titleLabel = nullptr;
    QLabel *m_modeBadge = nullptr;
    SvgCanvas *m_canvas = nullptr;
    QLabel *m_hintLabel = nullptr;
};

} // namespace CherryLink
