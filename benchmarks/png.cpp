#include "controller.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QQuickWindow>
#include <QTimer>
#include <iostream>
#ifdef __linux__
#  include <sys/resource.h>
#endif

using namespace dacoviewer;
namespace {
bool awaitSignal(QObject &object, const char *signal)
{
    QEventLoop loop;
    QTimer timeout;
    timeout.setSingleShot(true);
    QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
    QObject::connect(&object, signal, &loop, SLOT(quit()));
    timeout.start(30000);
    loop.exec();
    return timeout.isActive();
}
} // namespace
int benchmarkImage(Controller &controller, QQuickWindow &window, const QString &path)
{
    controller.open(QUrl::fromLocalFile(path));
    while (controller.busy())
        if (!awaitSignal(controller, SIGNAL(changed())))
            return 2;
    if (controller.imageInfo().isEmpty())
        return 3;
    auto qoi = controller.imageInfo()["qoi"].toBool();
    auto x = controller.imageInfo()["width"].toUInt() - 1;
    auto y = controller.imageInfo()["height"].toUInt() - 1;
    // Allow the initial viewport request to settle before simulating a click.
    QEventLoop warm;
    QTimer::singleShot(200, &warm, &QEventLoop::quit);
    warm.exec();
    while (controller.resolving())
        if (!awaitSignal(controller, SIGNAL(pointChanged())))
            return 4;
    QElapsedTimer clock;
    clock.start();
    controller.pin(int(x), int(y));
    if (!awaitSignal(controller, SIGNAL(pointChanged()))
        || !awaitSignal(window, SIGNAL(frameSwapped())) || controller.point()["x"].toUInt() != x)
        return 5;
    std::cout << "pin to frame " << clock.nsecsElapsed() / 1e6 << " ms\n";
    controller.cancel();
    {
        Worker worker;
        Job job{ 1, path.toStdString(), qoi ? Format::Qoi : Format::Png };
        job.limits.metadata = 2048;
        worker.open(job);
        auto wait = [&] {
            QElapsedTimer guard;
            guard.start();
            while (guard.elapsed() < 30000) {
                if (auto reply = worker.poll())
                    return *reply;
                std::this_thread::sleep_for(std::chrono::microseconds(100));
            }
            return Reply{ };
        };
        if (!std::holds_alternative<PageReply>(wait()))
            return 6;
        auto analysis = std::get<Snapshot>(wait());
        if (!analysis || (!analysis->png && !analysis->qoi))
            return 7;
        clock.start();
        worker.png({ 1, 1, 1, { x, y } });
        auto reply = wait();
        if (!std::holds_alternative<PngReply>(reply)
            || (qoi ? !std::get<PngReply>(reply).qoi : !std::get<PngReply>(reply).replayed))
            return 8;
        std::cout << "forced replay " << clock.nsecsElapsed() / 1e6 << " ms\n";
        worker.open(job);
        if (!std::holds_alternative<PageReply>(wait()))
            return 9;
        clock.restart();
        worker.cancel();
    }
    std::cout << "cancel through join " << clock.nsecsElapsed() / 1e6 << " ms\n";
#ifdef __linux__
    rusage usage{ };
    getrusage(RUSAGE_SELF, &usage);
    std::cout << "peak RSS " << usage.ru_maxrss << " KiB\n";
#endif
    return 0;
}
