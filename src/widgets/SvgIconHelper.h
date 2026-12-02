#pragma once

#include <QColor>
#include <QIcon>
#include <QPixmap>
#include <QSize>
#include <QString>

namespace CherryLink
{

/**
 * @brief SVG 矢量图标加载与主题动态着色工具（支持 HiDPI 无损缩放与缓存）
 */
class SvgIconHelper final
{
public:
    static QPixmap renderPixmap(const QString &resourcePath,
                                const QSize &logicalSize,
                                const QColor &tintColor,
                                qreal devicePixelRatio = 1.0);

    static QIcon tintedIcon(const QString &resourcePath,
                            const QColor &tintColor,
                            const QSize &baseSize = QSize(20, 20));

    static void clearCache();
};

} // namespace CherryLink
