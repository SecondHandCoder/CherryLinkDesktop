#include "widgets/SvgIconHelper.h"

#include <QApplication>
#include <QFile>
#include <QHash>
#include <QPainter>
#include <QScreen>
#include <QSvgRenderer>

namespace CherryLink
{
namespace
{
QHash<QString, QPixmap> &pixmapCache()
{
    static QHash<QString, QPixmap> cache;
    return cache;
}

QByteArray loadTintedSvg(const QString &resourcePath, const QColor &tintColor)
{
    QFile file(resourcePath);
    if (!file.open(QIODevice::ReadOnly))
    {
        return {};
    }
    QString svgText = QString::fromUtf8(file.readAll());
    if (tintColor.isValid())
    {
        const QString hex = tintColor.name(QColor::HexRgb);
        svgText.replace(QStringLiteral("#000000"), hex, Qt::CaseInsensitive);
        svgText.replace(QStringLiteral("currentColor"), hex, Qt::CaseInsensitive);
    }
    return svgText.toUtf8();
}
} // namespace

QPixmap SvgIconHelper::renderPixmap(const QString &resourcePath,
                                    const QSize &logicalSize,
                                    const QColor &tintColor,
                                    qreal devicePixelRatio)
{
    const qreal dpr = (devicePixelRatio > 0.0) ? devicePixelRatio
                                              : (qApp ? qApp->devicePixelRatio() : 1.0);
    const QString cacheKey = QStringLiteral("%1|%2x%3|%4|%5")
                                 .arg(resourcePath)
                                 .arg(logicalSize.width())
                                 .arg(logicalSize.height())
                                 .arg(tintColor.name(QColor::HexArgb))
                                 .arg(dpr, 0, 'f', 2);

    auto &cache = pixmapCache();
    const auto it = cache.constFind(cacheKey);
    if (it != cache.constEnd())
    {
        return it.value();
    }

    const QByteArray svgData = loadTintedSvg(resourcePath, tintColor);
    if (svgData.isEmpty())
    {
        return {};
    }

    QSvgRenderer renderer(svgData);
    if (!renderer.isValid())
    {
        return {};
    }

    const QSize pixelSize(qMax(1, qRound(logicalSize.width() * dpr)),
                          qMax(1, qRound(logicalSize.height() * dpr)));
    QPixmap pixmap(pixelSize);
    pixmap.fill(Qt::transparent);
    pixmap.setDevicePixelRatio(dpr);

    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    renderer.render(&painter, QRectF(QPointF(0.0, 0.0), QSizeF(logicalSize)));

    cache.insert(cacheKey, pixmap);
    return pixmap;
}

QIcon SvgIconHelper::tintedIcon(const QString &resourcePath,
                                const QColor &tintColor,
                                const QSize &baseSize)
{
    QIcon icon;
    for (const qreal dpr : {1.0, 1.5, 2.0})
    {
        const QPixmap pm = renderPixmap(resourcePath, baseSize, tintColor, dpr);
        if (!pm.isNull())
        {
            icon.addPixmap(pm);
        }
    }
    return icon;
}

void SvgIconHelper::clearCache()
{
    pixmapCache().clear();
}

} // namespace CherryLink
