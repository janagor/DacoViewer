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
    if (app.arguments().contains("--smoke"))
        QTimer::singleShot(100, &app, &QCoreApplication::quit);
    return app.exec();
}
