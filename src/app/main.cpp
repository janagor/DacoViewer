#include "controller.h"
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QTimer>

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    QQmlApplicationEngine engine;
    engine.loadFromModule("DacoViewer", "Main");
    if (engine.rootObjects().size() != 1
        || !qobject_cast<QQuickWindow *>(engine.rootObjects().first()))
        return 1;
    auto *session = engine.rootObjects().first()->findChild<dacoviewer::Controller *>("session");
    if (!session)
        return 2;
#ifdef DACOVIEWER_PNG_BENCHMARK
    if (argc == 3
        && (app.arguments().at(1) == "--benchmark-png"
            || app.arguments().at(1) == "--benchmark-qoi")) {
        extern int benchmarkImage(dacoviewer::Controller &, QQuickWindow &, const QString &);
        return benchmarkImage(*session, *qobject_cast<QQuickWindow *>(engine.rootObjects().first()),
                              app.arguments().at(2));
    }
#endif
#ifdef DACOVIEWER_TEST_GUI
    if (app.arguments().contains("--test-viewer")) {
        extern int exerciseViewer(dacoviewer::Controller &, QObject &);
        return exerciseViewer(*session, *engine.rootObjects().first());
    }
#endif
    if (argc > 1 && !app.arguments().at(1).startsWith("--"))
        session->open(QUrl::fromLocalFile(app.arguments().at(1)));
    if (app.arguments().contains("--smoke"))
        QTimer::singleShot(100, &app, &QCoreApplication::quit);
    return app.exec();
}
