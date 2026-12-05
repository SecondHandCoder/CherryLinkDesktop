#include "app/MainWindow.h"
#include "app/ThemeManager.h"
#include "app/TranslationManager.h"
#include "widgets/SvgIconHelper.h"

#include <QApplication>
#include <QCoreApplication>
#include <QGuiApplication>
#include <QNetworkProxyFactory>

int main(int argc, char *argv[])
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    QGuiApplication::setHighDpiScaleFactorRoundingPolicy(
        Qt::HighDpiScaleFactorRoundingPolicy::PassThrough);
#else
    QCoreApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
    QCoreApplication::setAttribute(Qt::AA_UseHighDpiPixmaps);
#endif
    QCoreApplication::setAttribute(Qt::AA_DontCreateNativeWidgetSiblings);

    QApplication app(argc, argv);
    QNetworkProxyFactory::setUseSystemConfiguration(true);
    app.setOrganizationName(QStringLiteral("SecondHandCoder"));
    app.setOrganizationDomain(QStringLiteral("cherrylink.dev"));
    app.setApplicationName(QStringLiteral("CherryLinkDesktop"));
    app.setApplicationVersion(QStringLiteral(CHERRYLINK_APP_VERSION));

    CherryLink::TranslationManager::instance().applyInitialLanguage();
    CherryLink::ThemeManager::instance().applyInitialTheme();

    const QColor iconColor = CherryLink::ThemeManager::instance().palette().accent;
    app.setWindowIcon(CherryLink::SvgIconHelper::tintedIcon(
        QStringLiteral(":/icons/app-logo.svg"), iconColor, QSize(32, 32)));

    CherryLink::MainWindow window;
    window.show();

    return app.exec();
}
