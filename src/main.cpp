#include "ui/AppController.h"

#include <QFont>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>

int main(int argc, char* argv[]) {
    QGuiApplication app(argc, argv);
    app.setOrganizationName(QStringLiteral("FlowAlbum"));
    app.setApplicationName(QStringLiteral("FlowAlbum"));
    app.setApplicationVersion(QStringLiteral("1.0.0"));
    app.setWindowIcon(QIcon(QStringLiteral(":/icons/app-icon.svg")));

    // Clean modern sans-serif typography for Chinese + English metadata
    QFont defaultFont(QStringLiteral("Microsoft YaHei UI"));
    defaultFont.setStyleStrategy(QFont::PreferAntialias);
    app.setFont(defaultFont);

    // Use Basic style so custom minimalist dark styling renders cleanly
    QQuickStyle::setStyle(QStringLiteral("Basic"));

    ui::AppController controller;
    QString dataDirOverride;
    const QStringList args = app.arguments();
    for (int i = 1; i + 1 < args.size(); ++i) {
        if (args[i] == QStringLiteral("--data-dir")) {
            dataDirOverride = args[i + 1];
            break;
        }
    }
    if (!controller.initialize(dataDirOverride)) {
        return -1;
    }

    QObject::connect(&app, &QGuiApplication::aboutToQuit, &controller, &ui::AppController::saveSessionNow);

    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("appController"), &controller);
    engine.rootContext()->setContextProperty(QStringLiteral("albumModel"), controller.albumModel());
    engine.rootContext()->setContextProperty(QStringLiteral("trackModel"), controller.trackModel());
    engine.rootContext()->setContextProperty(QStringLiteral("lyricModel"), controller.lyricModel());
    engine.rootContext()->setContextProperty(QStringLiteral("eqController"), controller.eqController());
    engine.rootContext()->setContextProperty(QStringLiteral("audioOutputController"), controller.audioOutputController());
    engine.rootContext()->setContextProperty(QStringLiteral("cdController"), controller.cdController());
    engine.rootContext()->setContextProperty(QStringLiteral("libraryMetaController"), controller.libraryMetaController());
    engine.rootContext()->setContextProperty(QStringLiteral("windowHelper"), controller.windowHelper());

    QObject::connect(
        &engine,
        &QQmlApplicationEngine::objectCreationFailed,
        &app,
        []() { QCoreApplication::exit(-1); },
        Qt::QueuedConnection
    );

    engine.loadFromModule(QStringLiteral("FlowAlbum"), QStringLiteral("Main"));
    return app.exec();
}
