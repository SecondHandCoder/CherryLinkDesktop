#include "app/ThemeManager.h"

#include "core/AppConfig.h"
#include "widgets/SvgIconHelper.h"

#include <QApplication>
#include <QFile>
#include <QPalette>
#include <QStyleFactory>

namespace CherryLink
{

ThemeManager &ThemeManager::instance()
{
    static ThemeManager inst;
    return inst;
}

ThemeManager::ThemeManager(QObject *parent)
    : QObject(parent)
{
    updatePalette(ThemeMode::Light);
}

void ThemeManager::applyInitialTheme()
{
    const ThemeMode mode = AppConfig::instance().theme();
    m_theme = mode;
    updatePalette(mode);
    applyStyleSheet(mode);
}

void ThemeManager::setTheme(ThemeMode mode)
{
    if (m_theme == mode)
    {
        return;
    }
    m_theme = mode;
    AppConfig::instance().setTheme(mode);
    SvgIconHelper::clearCache();
    updatePalette(mode);
    applyStyleSheet(mode);
    emit themeChanged(mode);
}

void ThemeManager::toggleTheme()
{
    setTheme(m_theme == ThemeMode::Light ? ThemeMode::Dark : ThemeMode::Light);
}

void ThemeManager::updatePalette(ThemeMode mode)
{
    m_palette.mode = mode;
    if (mode == ThemeMode::Dark)
    {
        m_palette.windowBg = QColor(0x11, 0x15, 0x1C);
        m_palette.surfaceBg = QColor(0x17, 0x1C, 0x26);
        m_palette.surfaceAltBg = QColor(0x1D, 0x24, 0x30);
        m_palette.sidebarBg = QColor(0x17, 0x1C, 0x26);
        m_palette.titleBarBg = QColor(0x17, 0x1C, 0x26);
        m_palette.border = QColor(0x26, 0x2E, 0x3D);
        m_palette.textPrimary = QColor(0xE6, 0xEA, 0xF2);
        m_palette.textSecondary = QColor(0x9A, 0xA5, 0xB8);
        m_palette.textMuted = QColor(0x6C, 0x78, 0x8E);
        m_palette.accent = QColor(0x3B, 0x82, 0xF6);
        m_palette.accentSoft = QColor(0x1E, 0x2E, 0x4A);
        m_palette.success = QColor(0x22, 0xC5, 0x5E);
        m_palette.successSoft = QColor(0x15, 0x33, 0x24);
        m_palette.warning = QColor(0xF5, 0x9E, 0x0B);
        m_palette.warningSoft = QColor(0x2B, 0x21, 0x11);
        m_palette.danger = QColor(0xEF, 0x44, 0x44);
        m_palette.dangerSoft = QColor(0x3A, 0x19, 0x1D);
        m_palette.terminalBg = QColor(0x0D, 0x11, 0x17);
        m_palette.terminalFg = QColor(0xE2, 0xE8, 0xF0);
        m_palette.hexOffsetFg = QColor(0x7D, 0xB4, 0xFF);
        m_palette.hexModifiedBg = QColor(0x3B, 0x26, 0x10);
        m_palette.hexModifiedFg = QColor(0xFB, 0xBF, 0x24);
    }
    else
    {
        m_palette.windowBg = QColor(0xF4, 0xF6, 0xF9);
        m_palette.surfaceBg = QColor(0xFF, 0xFF, 0xFF);
        m_palette.surfaceAltBg = QColor(0xF8, 0xFA, 0xFC);
        m_palette.sidebarBg = QColor(0xFF, 0xFF, 0xFF);
        m_palette.titleBarBg = QColor(0xFF, 0xFF, 0xFF);
        m_palette.border = QColor(0xE4, 0xE8, 0xEF);
        m_palette.textPrimary = QColor(0x18, 0x1C, 0x24);
        m_palette.textSecondary = QColor(0x4A, 0x55, 0x68);
        m_palette.textMuted = QColor(0x64, 0x74, 0x8B);
        m_palette.accent = QColor(0x25, 0x63, 0xEB);
        m_palette.accentSoft = QColor(0xEA, 0xF2, 0xFF);
        m_palette.success = QColor(0x16, 0xA3, 0x4A);
        m_palette.successSoft = QColor(0xEC, 0xFD, 0xF3);
        m_palette.warning = QColor(0xD9, 0x77, 0x06);
        m_palette.warningSoft = QColor(0xFF, 0xFB, 0xEB);
        m_palette.danger = QColor(0xDC, 0x26, 0x26);
        m_palette.dangerSoft = QColor(0xFE, 0xF2, 0xF2);
        m_palette.terminalBg = QColor(0xFF, 0xFF, 0xFF);
        m_palette.terminalFg = QColor(0x1E, 0x29, 0x3B);
        m_palette.hexOffsetFg = QColor(0x1D, 0x4E, 0xD8);
        m_palette.hexModifiedBg = QColor(0xFE, 0xF3, 0xC7);
        m_palette.hexModifiedFg = QColor(0xB4, 0x53, 0x09);
    }
}

void ThemeManager::applyStyleSheet(ThemeMode mode)
{
    if (!qApp)
    {
        return;
    }

    qApp->setStyle(QStyleFactory::create(QStringLiteral("Fusion")));

    QPalette pal;
    pal.setColor(QPalette::Window, m_palette.windowBg);
    pal.setColor(QPalette::WindowText, m_palette.textPrimary);
    pal.setColor(QPalette::Base, m_palette.surfaceBg);
    pal.setColor(QPalette::AlternateBase, m_palette.surfaceAltBg);
    pal.setColor(QPalette::Text, m_palette.textPrimary);
    pal.setColor(QPalette::Button, m_palette.surfaceBg);
    pal.setColor(QPalette::ButtonText, m_palette.textPrimary);
    pal.setColor(QPalette::Highlight, m_palette.accent);
    pal.setColor(QPalette::HighlightedText, Qt::white);
    qApp->setPalette(pal);

    const QString qssPath = (mode == ThemeMode::Dark) ? QStringLiteral(":/themes/dark.qss")
                                                      : QStringLiteral(":/themes/light.qss");
    QFile file(qssPath);
    if (file.open(QIODevice::ReadOnly | QIODevice::Text))
    {
        qApp->setStyleSheet(QString::fromUtf8(file.readAll()));
    }
}

} // namespace CherryLink
