#include "controller.h"
#include <QFile>
#include <QTemporaryDir>
#include <QEventLoop>
#include <QTimer>

int exerciseViewer(dacoviewer::Controller &controller, QObject &window)
{
    auto *playback = window.findChild<QObject *>("packetPlayback");
    if (!playback)
        return 9;
    auto beginPlayback = [playback] {
        return playback->setProperty("running", true) && playback->property("running").toBool();
    };
    QTemporaryDir directory;
    auto good = QByteArray::fromHex(
            "44524c3100000000010400000002000000f1080d9b8141ff000000000000000000000000");
    auto corrupt = good;
    corrupt[17] = '0';
    auto multi = good.left(23) + good.mid(8);
    unsigned index = 0;
    for (auto &data : { good, multi, QByteArray("unknown"), good.left(22), corrupt, good }) {
        QFile file(directory.filePath(QString("測試%1.bin").arg(++index)));
        if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size())
            return 3;
        file.close();
        auto url = QUrl::fromLocalFile(file.fileName());
        if (index == 2) {
            if (!beginPlayback())
                return 10;
            controller.open(url);
            if (playback->property("running").toBool())
                return 11;
        } else {
            controller.open(url);
            if (!beginPlayback())
                return 12;
            controller.cancel();
            if (playback->property("running").toBool())
                return 13;
            controller.open(url);
        }
        QEventLoop loop;
        QTimer tick;
        QObject::connect(&tick, &QTimer::timeout, &loop, [&] {
            if (!controller.busy())
                loop.quit();
        });
        tick.start(20);
        loop.exec();
        if (index == 2) {
            QEventLoop afterTick;
            QTimer::singleShot(600, &afterTick, &QEventLoop::quit);
            afterTick.exec();
            if (!controller.selectedId().isEmpty() || controller.packetCount() != 2)
                return 14;
            if (!beginPlayback())
                return 15;
            controller.replay("8");
            if (playback->property("running").toBool())
                return 16;
            loop.exec();
        }
        if (data == good || data == multi) {
            if (controller.failed())
                return 4;
            controller.hit(false, 2, 5);
            if (!controller.detail().contains("Repeat"))
                return 5;
#ifdef DACOVIEWER_CODEC
            controller.hit(true, 0, 3);
            if (!controller.detail().contains("Verified"))
                return 6;
#endif
        }
        if (index == 4 && !controller.failed())
            return 7;
#ifdef DACOVIEWER_CODEC
        if (index == 5 && !controller.failed())
            return 8;
#endif
    }
    return 0;
}
