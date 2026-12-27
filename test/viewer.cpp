#include "controller.h"
#include <QFile>
#include <QTemporaryDir>
#include <QEventLoop>
#include <QTimer>
#ifdef DACOVIEWER_CODEC
#  include "vectors.h"
#endif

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
#ifdef DACOVIEWER_CODEC
    using namespace dacoviewer;
    auto finish = [&] {
        QEventLoop loop;
        QObject::connect(&controller, &Controller::changed, &loop, [&] {
            if (!controller.busy())
                loop.quit();
        });
        if (controller.busy())
            loop.exec();
        return !controller.failed();
    };
    auto selectUnit = [&](unsigned ordinal) {
        auto *model = controller.structure();
        for (int row = 0; row < model->rowCount(); ++row) {
            controller.chooseIndex(model->index(row, 0));
            if (controller.canInspect()
                && controller.detail().contains(QString("value %1\n").arg(ordinal))) {
                controller.inspectUnit();
                return true;
            }
        }
        return false;
    };
    for (auto &example : examples) {
        auto wire = vectorBytes(example.name);
        QFile file(directory.filePath(
                QString::fromLatin1(example.name.data(), qsizetype(example.name.size()))));
        if (!file.open(QIODevice::WriteOnly)
            || file.write(reinterpret_cast<const char *>(wire.data()), qint64(wire.size()))
                    != qint64(wire.size()))
            return 17;
        file.close();
        auto mode = int(example.mode);
        controller.open(QUrl::fromLocalFile(file.fileName()), mode);
        if (controller.rawVersion(mode))
            controller.applyRaw(mode, 4096, 3, 0, 2, { });
        if (!finish() || controller.canReplay() || controller.canCompare())
            return 18;
        if (example.unit) {
            if (!selectUnit(example.unit))
                return 19;
            if (!finish() || !controller.canInspect())
                return 20;
            if ((example.format >= Format::Zip && example.format <= Format::TarBzip)
                || example.format == Format::SevenZip) {
                if (!controller.summary().contains(QString("Entry %1").arg(example.unit)))
                    return 24;
            }
        }
        if (bool(controller.output()->rowCount()) != bool(example.length))
            return 21;
        if (example.format >= Format::Qoi && example.format <= Format::Tiff) {
            if (controller.thumbnail().isEmpty() || !controller.pixel(0.1, 0.1).contains("RGBA"))
                return 22;
        } else if (example.format != Format::Flac && !controller.thumbnail().isEmpty())
            return 23;
    }
    for (auto format : { Format::Zip, Format::SevenZip, Format::Tar }) {
        auto wire = vectorBytes(format == Format::Zip                ? "two.zip"
                                        : format == Format::SevenZip ? "copy.7z"
                                                                     : "override.tar");
        if (format == Format::Tar) {
            Bytes second(wire.begin(), wire.begin() + 2048);
            wire.insert(wire.begin() + 2048, second.begin(), second.end());
        } else {
            wire[format == Format::Zip ? 35 : 32] ^= Byte{ 1 };
        }
        if (format == Format::Zip) {
            // A literal percent in either copy of the archive name must
            // survive the detail pane's numeric formatting.
            for (auto at : { 69u, 175u }) {
                wire[at] = wire[at + 2] = Byte{ '%' };
                wire[at + 1] = Byte{ '1' };
                wire[at + 3] = Byte{ '2' };
            }
        }
        QFile file(directory.filePath("selection.bin"));
        if (!file.open(QIODevice::WriteOnly)
            || file.write(reinterpret_cast<const char *>(wire.data()), qint64(wire.size()))
                    != qint64(wire.size()))
            return 25;
        file.close();
        controller.open(QUrl::fromLocalFile(file.fileName()));
        if (!finish() || !selectUnit(1) || finish() != (format == Format::Tar)
            || !controller.summary().contains("Entry 1") || !controller.canInspect())
            return 26;
        if (format != Format::SevenZip) {
            if (!selectUnit(2) || !finish() || !controller.summary().contains("Entry 2")
                || !controller.canInspect() || !controller.detail().startsWith("2  "))
                return 27;
            if (format == Format::Zip
                && !controller.detail().startsWith(
                        "2  %1%2   ·   value 2\nInput bits [1032, 1432)   ·   400 bits"))
                return 28;
        }
    }
#endif
    return 0;
}
