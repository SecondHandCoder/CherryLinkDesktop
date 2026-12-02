#pragma once

#include "core/HardwareTypes.h"

#include <QColor>
#include <QObject>

namespace CherryLink
{

/**
 * @brief 自绘控件（VT100 终端、Hex 编辑器、SVG 引脚图）共用的主题色板
 */
struct ThemePalette
{
    ThemeMode mode = ThemeMode::Light;
    QColor windowBg;
    QColor surfaceBg;
    QColor surfaceAltBg;
    QColor sidebarBg;
    QColor titleBarBg;
    QColor border;
    QColor textPrimary;
    QColor textSecondary;
    QColor textMuted;
    QColor accent;
    QColor accentSoft;
    QColor success;
    QColor successSoft;
    QColor warning;
    QColor warningSoft;
    QColor danger;
    QColor dangerSoft;
    QColor terminalBg;
    QColor terminalFg;
    QColor hexOffsetFg;
    QColor hexModifiedBg;
    QColor hexModifiedFg;
};

/**
 * @brief 全局黑白主题管理器（支持运行期热切换 QSS + ThemePalette）
 */
class ThemeManager final : public QObject
{
    Q_OBJECT

public:
    static ThemeManager &instance();

    void applyInitialTheme();
    ThemeMode currentTheme() const { return m_theme; }
    void setTheme(ThemeMode mode);
    void toggleTheme();

    const ThemePalette &palette() const { return m_palette; }

signals:
    void themeChanged(CherryLink::ThemeMode mode);

private:
    explicit ThemeManager(QObject *parent = nullptr);
    ~ThemeManager() override = default;

    Q_DISABLE_COPY_MOVE(ThemeManager)

    void updatePalette(ThemeMode mode);
    void applyStyleSheet(ThemeMode mode);

    ThemeMode m_theme = ThemeMode::Light;
    ThemePalette m_palette;
};

} // namespace CherryLink
