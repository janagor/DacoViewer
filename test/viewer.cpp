#include "controller.h"
#include "huffmangraph.h"
#include <QFile>
#include <QMouseEvent>
#include <QQuickWindow>
#include <QQuickItem>
#include <QTemporaryDir>
#include <QEventLoop>
#include <QTimer>
#include <QCoreApplication>
#include <QPointer>
#include <QElapsedTimer>
#ifdef DACOVIEWER_CODEC
#  include "vectors.h"
#endif

int exerciseViewer(dacoviewer::Controller &controller, QObject &window)
{
    auto pause = [] {
        QEventLoop frame;
        QTimer::singleShot(100, &frame, &QEventLoop::quit);
        frame.exec();
    };
    auto untilRendered = [&](auto ready) {
        QElapsedTimer watch;
        watch.start();
        do {
            pause();
            if (ready())
                return true;
        } while (watch.elapsed() < 5000);
        return false;
    };
    auto narrowFileView = [&] {
        auto *view = window.findChild<QQuickItem *>("fileView");
        auto *input = window.findChild<QQuickItem *>("inputBytes");
        window.setProperty("width", 700);
        if (!view || !input || !untilRendered([&] {
                return view->isVisible() && view->width() > 0 && view->width() <= 700
                        && view->property("contentWidth").toDouble() >= 1130
                        && input->width() >= 840;
            }))
            return false;
        view->setProperty("contentX", view->property("contentWidth").toDouble() - view->width());
        bool reachable =
                untilRendered([&] { return input->mapToScene({ input->width(), 0 }).x() <= 700; });
        window.setProperty("width", 1300);
        pause();
        return reachable;
    };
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
    if (!narrowFileView())
        return 41;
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
    auto resolve = [&] {
        QElapsedTimer watch;
        watch.start();
        while ((controller.busy() || controller.resolving()) && watch.elapsed() < 5000)
            QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        return !controller.busy() && !controller.resolving() && !controller.failed();
    };
    QFile pngFile(directory.filePath("worked.png"));
    auto data = vectorBytes("worked.png");
    if (!pngFile.open(QIODevice::WriteOnly)
        || pngFile.write(reinterpret_cast<const char *>(data.data()), qint64(data.size()))
                != qint64(data.size()))
        return 29;
    pngFile.close();
    controller.open(QUrl::fromLocalFile(pngFile.fileName()));
    if (!resolve())
        return 30;
    auto *panel = window.findChild<QObject *>("pngInspector");
    QPointer<QObject> timer = window.findChild<QObject *>("pngPlayback");
    if (!panel || !timer || !timer->setProperty("running", true))
        return 31;
    controller.pin(1, 1);
    if (timer->property("running").toBool() || !resolve())
        return 32;
    auto *quick = qobject_cast<QQuickWindow *>(&window);
    auto selected = controller.point();
    auto *raster = panel->findChild<QQuickItem *>("pngRaster");
    auto gesture = [&](QQuickItem *item, QPointF point, QPointF delta = { }, bool twice = false,
                       Qt::MouseButton button = Qt::LeftButton) {
        if (!item || !item->isVisible())
            return false;
        auto at = item->mapToScene(point);
        auto send = [&](QEvent::Type type) {
            QMouseEvent event(type, at, quick->mapToGlobal(at.toPoint()),
                              type == QEvent::MouseMove ? Qt::NoButton : button,
                              type == QEvent::MouseButtonRelease ? Qt::NoButton : button,
                              Qt::NoModifier);
            QCoreApplication::sendEvent(quick, &event);
        };
        send(QEvent::MouseButtonPress);
        if (!delta.isNull()) {
            at += delta;
            send(QEvent::MouseMove);
        }
        send(QEvent::MouseButtonRelease);
        if (twice) {
            send(QEvent::MouseButtonPress);
            send(QEvent::MouseButtonDblClick);
            send(QEvent::MouseButtonRelease);
        }
        return resolve();
    };
    auto click = [&](QQuickItem *item) {
        return item && gesture(item, item->boundingRect().center());
    };
    std::function<QQuickItem *(QQuickItem *, QString)> find = [&](QQuickItem *parent,
                                                                  QString name) -> QQuickItem * {
        if (parent->objectName() == name)
            return parent;
        for (auto *child : parent->childItems())
            if (auto *result = find(child, name))
                return result;
        return nullptr;
    };
    if (!raster || !untilRendered([&] { return panel->findChild<QQuickItem *>("pngBits"); })
        || panel->property("stage").toInt() != 5 || panel->property("frame").toInt() != 0
        || !click(find(quick->contentItem(), "pngStage5"))
        || !untilRendered([&] { return panel->findChild<QQuickItem *>("pngPixel"); })
        || panel->findChild<QQuickItem *>("pngHeat")
        || !click(find(quick->contentItem(), "pngCell11"))
        || controller.point()["sample"].toInt() != 110)
        return 88;
    QKeyEvent key(QEvent::KeyPress, Qt::Key_Right, Qt::NoModifier);
    QCoreApplication::sendEvent(quick, &key);
    if (!resolve() || controller.point()["sample"].toInt() != 120)
        return 89;
    auto pressItem = [&](const QString &name) {
        pause();
        return click(find(quick->contentItem(), name));
    };
    auto swatch = [&](int i) {
        auto *item = find(quick->contentItem(), "pngSwatch" + QString::number(i));
        return item ? item->property("color").value<QColor>() : QColor();
    };
    if (!controller.point()["combined"].toBool() || swatch(12) != QColor(120, 12, 14)
        || !pressItem("pngChannel1") || swatch(12) != QColor(0, 12, 0)
        || swatch(11) != QColor(0, 10, 0) || !pressItem("pngGrayscale")
        || swatch(12) != QColor(12, 12, 12))
        return 145;
    auto zoom = panel->property("zoom").toDouble();
    if (!gesture(raster,
                 { panel->property("ox").toDouble() + 1.5 * zoom,
                   panel->property("oy").toDouble() + 1.5 * zoom })
        || !controller.point()["combined"].toBool() || controller.point()["x"].toInt() != 1)
        return 146;
    panel->setProperty("stage", 1);
    if (!pressItem("pngPredictor2") || controller.point()["residual"].toInt() != 3
        || controller.point()["combined"].toBool() || !pressItem("pngCombined"))
        return 147;
    panel->setProperty("stage", 2);
    if (!pressItem("pngChannel1") || !pressItem("pngByteAt13")
        || controller.point()["token"].toInt() != 14)
        return 148;
    for (int stage : { 3, 4, 5 }) {
        panel->setProperty("stage", stage);
        if (!pressItem("pngProducer12") || controller.point()["token"].toInt() != 13
            || controller.point()["at"].toInt() != 12 || !pressItem("pngProducer13")
            || controller.point()["token"].toInt() != 14)
            return 149;
    }
    controller.pin(1, 1);
    if (!resolve())
        return 150;
    // No event processing between requesting a dependency and returning.
    // The pending lookup must lose to the newly requested original pin.
    for (bool neighbor : { true, false }) {
        panel->setProperty("stage", 1);
        if (neighbor)
            controller.followPixel(0, 1);
        else
            controller.locate(int(Locate::Filtered), 7);
        if (!controller.resolving() || !QMetaObject::invokeMethod(panel, "back") || !resolve()
            || controller.point()["sample"].toInt() != 120 || !controller.breadcrumb().isEmpty())
            return 101;
    }
    const char *names[] = { "pngPixel", "pngHeat", "pngRows", "pngLz", "pngTree", "pngBits" };
    for (auto size : { QSize(700, 660), QSize(1300, 820) }) {
        quick->resize(size);
        pause();
        for (int i = 0; i < 6; ++i) {
            panel->setProperty("stage", i);
            pause();
            auto *stage = panel->findChild<QQuickItem *>(names[i]);
            auto *heat = panel->findChild<QQuickItem *>("pngHeat");
            auto image = quick->grabWindow();
            if (!stage || !stage->isVisible() || stage->height() < 60 || image.isNull()
                || panel->findChild<QQuickItem *>("pngRaster") != raster || bool(heat) != (i == 1)
                || (heat && heat->size() != raster->size())
                || (size.width() == 700
                    && stage->mapToScene({ }).y() >= raster->mapToScene({ }).y()))
                return 90;
            if (size.width() == 700 && (i == 3 || i == 5)) {
                // In the stacked layout the detail view is short enough that
                // scrolling can bring its content over the producer buttons.
                auto *strip = find(quick->contentItem(), "pngProducers");
                if (!strip || !resolve() || !stage->setProperty("contentY", 0.0))
                    return 160;
                pause();
                auto stripImage = [&] {
                    auto rect = strip->mapRectToScene(strip->boundingRect().adjusted(2, 2, -2, -4));
                    auto scale = quick->devicePixelRatio();
                    return quick->grabWindow().copy(
                            QRectF(rect.topLeft() * scale, rect.size() * scale).toAlignedRect());
                };
                auto before = stripImage();
                if (before.isNull() || !stage->setProperty("contentY", 65.0))
                    return 161;
                pause();
                if (stage->property("contentY").toDouble() < 60 || stripImage() != before
                    || !pressItem("pngProducer12") || controller.point()["at"].toInt() != 12)
                    return 162;
                if (i == 3 && !untilRendered([&] {
                        auto *tokens = find(stage, "pngTokenStrip");
                        auto *active = find(stage, "pngActiveToken");
                        return tokens && active && tokens->property("current").toInt() == 13
                                && active->property("highlighted").toBool()
                                && tokens->boundingRect().contains(
                                        active->mapRectToItem(tokens, active->boundingRect()))
                                && stage->boundingRect().contains(
                                        active->mapRectToItem(stage, active->boundingRect()));
                    }))
                    return 170;
                if (!pressItem("pngProducer11") || controller.point()["at"].toInt() != 11)
                    return 162;
                // The ribbon is taller than the viewport. All selected digits
                // must still fit, even if the file buttons need a scroll.
                if (i == 5 && !untilRendered([&] {
                        auto fields = controller.point()["bitGroups"].toList();
                        int count = 0;
                        for (int j = 0; j < fields.size(); ++j) {
                            auto field = fields[j].toMap();
                            if (!field["selected"].toBool())
                                continue;
                            auto digits = field["bits"].toString();
                            for (int k = 0; k < digits.size(); ++k) {
                                auto *bit = find(stage, QString("pngBit%1_%2").arg(j).arg(k));
                                if (!bit
                                    || !stage->boundingRect().contains(
                                            bit->mapRectToItem(stage, bit->boundingRect())))
                                    return false;
                                ++count;
                            }
                        }
                        return count == 8;
                    }))
                    return 167;
            }
            if (i == 4) {
                auto *graph = stage->findChild<HuffmanGraph *>("pngGraph");
                auto press = [&](QString name) { return click(find(stage, name)); };
                auto shortcut = [&](int code) {
                    QKeyEvent keyPress(QEvent::KeyPress, code, Qt::NoModifier);
                    QCoreApplication::sendEvent(quick, &keyPress);
                };
                if (!graph || graph->height() < 55 || graph->zoom() >= .05
                    || graph->describe("00111010") != "Literal 10")
                    return 120;
                auto selectedLeaf = graph->position("00111010");
                auto other = graph->position("00111011");
                if (!gesture(graph, other) || !stage->property("inspecting").toBool()
                    || stage->property("prefix").toString() != "00111011"
                    || controller.point()["sample"].toInt() != 120)
                    return 97;
                auto zoom = graph->zoom();
                auto anchor = graph->mapToScene(other);
                QWheelEvent wheel(anchor, quick->mapToGlobal(anchor.toPoint()), { }, QPoint(0, 120),
                                  Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
                QCoreApplication::sendEvent(quick, &wheel);
                if (graph->zoom() <= zoom
                    || (other - graph->position("00111011")).manhattanLength() > .01)
                    return 121;
                shortcut(Qt::Key_S);
                if (graph->zoom() <= zoom || !graph->boundingRect().contains(graph->position(""))
                    || !graph->boundingRect().contains(graph->position("00111011")))
                    return 135;
                shortcut(Qt::Key_F);
                if (graph->zoom() != zoom || !gesture(graph, graph->position("0"), { }, true)
                    || graph->position("00111011").x() != -1
                    || !gesture(graph, graph->position("0"), { }, true)
                    || graph->position("00111011") != other)
                    return 122;
                // Fitting a folded root leaves only one node. Unfolding it
                // must refit the entire alphabet, including both extremes.
                if (!gesture(graph, graph->position(""), { }, true))
                    return 142;
                shortcut(Qt::Key_F);
                if (graph->zoom() != 1 || !gesture(graph, graph->position(""), { }, true)
                    || graph->zoom() != zoom
                    || !graph->boundingRect().contains(graph->position("0000000"))
                    || !graph->boundingRect().contains(graph->position("111111111")))
                    return 143;
                if (!gesture(graph, other, { }, true) || graph->zoom() < 1)
                    return 134;
                pause();
                if (!press("pngCodeBit2") || stage->property("progress").toInt() != 3
                    || !press("pngPreviousBit") || stage->property("progress").toInt() != 2
                    || !press("pngNextBit") || stage->property("progress").toInt() != 3
                    || !press("pngBitRoot") || stage->property("progress").toInt() != 0
                    || !press("pngCodeBit7") || stage->property("progress").toInt() != 8)
                    return 123;
                graph->zoomBy(100);
                if (graph->zoom() != 6
                    || !gesture(graph, { graph->width() - 15, graph->height() - 16 })
                    || graph->center().x() < 235)
                    return 124;
                shortcut(Qt::Key_R);
                auto branch = graph->position("0");
                auto sibling = graph->position("1");
                if (!press("pngMove") || !gesture(graph, branch, { 16, 12 })
                    || (graph->position("00111010") - selectedLeaf - QPointF(16, 0))
                                    .manhattanLength()
                            > .01
                    || graph->position("1") != sibling)
                    return 125;
                controller.pin(0, 0);
                if (!resolve() || graph->position("0") == branch
                    || stage->property("inspecting").toBool()
                    || stage->property("path") != controller.point()["literalCode"])
                    return 126;
                controller.pin(1, 1);
                if (!resolve() || !gesture(graph, graph->position("00111011"))
                    || !press("pngExpand"))
                    return 127;
                pause();
                auto split = panel->property("split");
                if (panel->property("workspace").toInt() != 1 || !press("pngFull"))
                    return 128;
                pause();
                if (raster->isVisible() || !press("pngFull"))
                    return 129;
                pause();
                if (!raster->isVisible() || panel->property("split") != split
                    || graph->zoom() != zoom || stage->property("prefix") != "00111011"
                    || graph->position("0") == branch)
                    return 130;
                shortcut(Qt::Key_R);
                if (graph->position("0") != branch || !press("pngBitPlay"))
                    return 131;
                auto *walk = stage->findChild<QObject *>("pngTraversal");
                auto *selector = stage->findChild<QQuickItem *>("pngAlphabet");
                if (!walk || !walk->property("running").toBool() || !selector
                    || !selector->setProperty("currentIndex", 1)
                    || walk->property("running").toBool()
                    || graph->describe("00001") != "Distance 1"
                    || !selector->setProperty("currentIndex", 2) || graph->isVisible()
                    || !selector->setProperty("currentIndex", 0))
                    return 132;
                // Resize the shared image area, then restore it with the keyboard.
                auto *divider = panel->findChild<QQuickItem *>("pngDivider");
                int original = panel->property("extent").toInt();
                bool narrow = size.width() == 700;
                if (!divider
                    || !gesture(divider, divider->boundingRect().center(),
                                narrow ? QPointF(0, 20) : QPointF(20, 0))
                    || panel->property("extent").toInt() >= original)
                    return 136;
                divider->forceActiveFocus();
                shortcut(narrow ? Qt::Key_Up : Qt::Key_Left);
                if (qAbs(panel->property("extent").toInt() - original) > 1
                    || controller.point()["sample"].toInt() != 120)
                    return 137;
                auto *details = panel->findChild<QQuickItem *>("pngDetails");
                if (!click(details) || !details->property("checked").toBool())
                    return 98;
                pause();
                auto *search = panel->findChild<QQuickItem *>("pngCodeSearch");
                if (narrow) {
                    // With details open, the optional summary and footer
                    // used to squeeze out the graph just above 580 px.
                    for (int height : { 660, 710, 730 }) {
                        quick->resize(750, height);
                        pause();
                        auto *last = find(stage, "pngCodeBit7");
                        if (!last || !last->isVisible() || graph->height() < 60
                            || last->mapToItem(stage, { 0, last->height() }).y() > stage->height()
                            || quick->grabWindow().isNull())
                            return 144;
                    }
                    quick->resize(size);
                    pause();
                }
                if (!search || !click(search) || graph->height() < 60)
                    return 138;
                graph->zoomBy(2);
                auto beforeKey = graph->zoom();
                QKeyEvent type(QEvent::KeyPress, Qt::Key_R, Qt::NoModifier, "r");
                QCoreApplication::sendEvent(quick, &type);
                if (search->property("text") != "r" || graph->zoom() != beforeKey
                    || !click(details))
                    return 99;
            }
        }
    }
    auto focusedField = [&](int row, int column, int bit) {
        return untilRendered([&] {
            auto *digit = find(quick->contentItem(), "pngFocusedBit");
            auto *file = window.findChild<QQuickItem *>("fileView");
            auto target = window.findChild<QQuickItem *>("inputBytes")->property("target").toMap();
            if (!digit || !file || !file->isVisible() || target["row"].toInt() != row
                || target["column"].toInt() != column || target["bit"].toInt() != bit)
                return false;
            auto pos = digit->mapToItem(file, QPointF());
            return pos.x() >= 0 && pos.x() + digit->width() <= file->width() && pos.y() > 0
                    && pos.y() + digit->height() <= file->height();
        });
    };
    auto *bits = panel->findChild<QQuickItem *>("pngBits");
    if (!bits || controller.chunks().isEmpty() || !click(find(bits, "pngBit2_0"))
        || !bits->property("position").toString().contains("file 223.0"))
        return 91;
    // With four of eight bits revealed, only the first physical fragment
    // should be lit. The second begins five bits into this instruction.
    auto *firstBit = find(bits, "pngBit1_0");
    auto *laterBit = find(bits, "pngBit2_0");
    if (!firstBit || !laterBit || !panel->setProperty("phase", 0.5) || firstBit->opacity() != 1
        || laterBit->opacity() >= 1 || !panel->setProperty("phase", 1.0)
        || laterBit->opacity() != 1)
        return 182;
    // Open the second fragment before processing the pending tile reply.
    // It must retain focus at byte 223, bit 0, even after the refresh.
    controller.viewport(1, 1, 1, 1, 1);
    if (!controller.resolving() || !click(find(bits, "pngFragment2")) || !focusedField(27, 7, 0)
        || !window.property("showBytes").toBool()
        || !window.findChild<QObject *>("inputBytes")->property("binary").toBool())
        return 92;
    window.setProperty("showBytes", false);
    pause();
    if (panel->findChild<QQuickItem *>("pngRaster") != raster)
        return 93;
    // The R literal at (0,0) begins at bit 3 of file byte 80, column zero.
    quick->resize(700, 660);
    controller.pin(0, 0);
    // A pending change of sample invalidates the old ribbon links.
    auto *oldLink = find(quick->contentItem(), "pngFragment2");
    if (!controller.resolving() || !oldLink || oldLink->isEnabled()
        || !controller.pngLink("223", 2).isEmpty() || !resolve())
        return 102;
    auto openField = [&](int field, int row, int column, int bit) {
        pause();
        auto *ribbon = panel->findChild<QQuickItem *>("pngBits");
        if (!ribbon)
            return false;
        ribbon->setProperty("contentY",
                            ribbon->property("contentHeight").toDouble() - ribbon->height());
        pause();
        if (!click(find(ribbon, QString("pngFragment%1").arg(field))))
            return false;
        return focusedField(row, column, bit);
    };
    if (!openField(1, 10, 0, 3) || !controller.point()["pinned"].toBool()
        || !click(find(quick->contentItem(), "pngFocusedBit"))
        || window.property("showBytes").toBool() || controller.point()["sample"].toInt() != 88)
        return 103;
    controller.pin(1, 1);
    if (!resolve() || !openField(3, 31, 1, 3) || controller.point()["pinned"].toBool()
        || !controller.detail().contains("End of block"))
        return 104;
    window.setProperty("showBytes", false);
    quick->resize(1300, 820);
    if (!QMetaObject::invokeMethod(panel, "back") || !resolve()
        || controller.point()["sample"].toInt() != 120)
        return 105;
    for (int stage = 0; stage < 6; ++stage) {
        if (!QMetaObject::invokeMethod(panel, "advance", Q_ARG(int, stage)) || !resolve())
            return 33;
        if (panel->property("stage").toInt() != 5 - stage
            || controller.point()["sample"].toInt() != 120)
            return 34;
    }
    if (controller.point()["parts"] != selected["parts"])
        return 35;
    // A marker belongs to a row. Neither the Filter nor Pixel panel
    // should borrow offsets, predictor inputs or color from the first pixel.
    panel->setProperty("stage", 1);
    auto *markerButton = panel->findChild<QObject *>("pngFilterByte");
    int markerOutput = -2;
    auto scroll = QObject::connect(&controller, &Controller::scroll, &window,
                                   [&](int, int output) { markerOutput = output; });
    bool followed = markerButton && QMetaObject::invokeMethod(markerButton, "clicked") && resolve();
    QObject::disconnect(scroll);
    if (!followed)
        return 74;
    auto marker = controller.point();
    if (!marker["markerOnly"].toBool() || marker["at"].toInt() != 7 || marker["filter"].toInt() != 4
        || markerOutput != -1 || marker["parts"].toList().isEmpty())
        return 75;
    for (auto key : { "geometry", "colors", "rgba", "pixel", "sample", "left", "above", "corner",
                      "prediction", "formula", "result", "residual" })
        if (marker.contains(key))
            return 76;
    for (int stage : { 1, 0 }) {
        panel->setProperty("stage", stage);
        auto *summary = panel->findChild<QQuickItem *>("pngMarkerSummary");
        if (!summary || !summary->isVisible()
            || !summary->property("text").toString().contains("Paeth filter (4) · inflated byte 7")
            || panel->findChild<QObject *>("pngFilterByte"))
            return 77;
    }
    if (!QMetaObject::invokeMethod(panel, "back") || !resolve()
        || controller.point()["sample"].toInt() != 120
        || controller.point()["prediction"].toInt() != 110
        || controller.point()["parts"] != selected["parts"] || !controller.breadcrumb().isEmpty())
        return 78;
    // Switch directions on the same operation during playback. Stage
    // identity stays fixed while the step, equation and producer change.
    auto atStep = [&](int index, bool encoding) {
        auto *button = find(quick->contentItem(), "pngStage" + QString::number(index));
        auto *timeline = panel->findChild<QQuickItem *>("pngTimeline");
        int operation = encoding ? index : 5 - index;
        return button && timeline && button->property("highlighted").toBool()
                && button->property("operation").toInt() == operation
                && panel->property("stage").toInt() == operation
                && panel->property("frame").toInt() == index
                && timeline->property("value").toInt() == index
                && panel->findChild<QQuickItem *>(names[operation])
                && controller.point()["sample"].toInt() == 120;
    };
    auto equation = [&]() {
        auto *label = panel->findChild<QQuickItem *>("pngEquation");
        return label ? label->property("text").toString() : QString();
    };
    auto animatedEquation = [&](const QString &input, const QString &result) {
        return panel->setProperty("phase", 0.5) && equation().contains(input + " = …")
                && panel->setProperty("phase", 1.0) && equation().contains(input + " = " + result);
    };
    if (!pressItem("pngStage4") || !pressItem("pngChannel0") || !atStep(4, false)
        || !animatedEquation("(110 + 10) mod 256", "120") || !pressItem("pngPlay")
        || !timer->property("running").toBool() || !pressItem("pngCompression")
        || timer->property("running").toBool() || !atStep(1, true)
        || controller.point()["combined"].toBool() || controller.png()["filter"].toInt() != 4
        || !animatedEquation("(120 − 110) mod 256", "10") || !pressItem("pngBack")
        || !atStep(0, true))
        return 170;
    quick->resize(700, 660);
    for (int step = 0; step < 6; ++step) {
        if (step && !pressItem("pngStep"))
            return 171;
        pause();
        auto *visual = panel->findChild<QQuickItem *>("pngVisualization");
        if (!atStep(step, true) || !visual
            || visual->mapToScene({ }).y() <= raster->mapToScene({ }).y()
            || controller.point()["parts"] == selected["parts"])
            return 172;
        if (step == 4) {
            auto *code = panel->findChild<QQuickItem *>("pngTree");
            auto *root = find(code, "pngBitRoot");
            if (!root || !find(code, "pngCodeBit0") || root->property("text") != "Symbol"
                || !click(root) || code->property("progress").toInt() != 0
                || find(code, "pngCodeBit0")->property("text") != "·" || !pressItem("pngNextBit")
                || code->property("progress").toInt() != 1
                || find(code, "pngCodeBit0")->property("text")
                        != controller.point()["literalCode"].toString().left(1))
                return 173;
        }
    }
    auto *policy = panel->findChild<QQuickItem *>("pngPolicy");
    auto *status = panel->findChild<QQuickItem *>("pngRunStatus");
    if (!policy || !status || !policy->setProperty("currentIndex", 1)
        || !status->property("text").toString().contains("Pending Sub")
        || controller.png()["filter"].toInt() != 4 || !pressItem("pngEncode") || !atStep(5, true)
        || controller.png()["filter"].toInt() != 1
        || !controller.png()["comparison"].toString().contains("Verified Sub"))
        return 174;
    // The last request must win even if it races an in-memory restoration.
    controller.pngRun(-1);
    controller.pngRun(2);
    controller.pngRun(-1);
    if (!resolve() || !atStep(0, false) || controller.png()["filter"].toInt() != -1
        || controller.point()["parts"] != selected["parts"] || !openField(2, 27, 7, 0))
        return 175;
    window.setProperty("showBytes", false);
    quick->resize(1300, 820);
    if (!pressItem("pngStage1") || !pressItem("pngExpand") || !pressItem("pngCompression")
        || !atStep(4, true) || panel->property("workspace").toInt() != 1 || !pressItem("pngExpand"))
        return 176;
    auto *divider = panel->findChild<QQuickItem *>("pngDivider");
    int initial = panel->property("extent").toInt();
    if (!divider || !gesture(divider, divider->boundingRect().center(), { -25, 0 }))
        return 177;
    int resized = panel->property("extent").toInt();
    if (resized >= initial || !pressItem("pngDecompression") || !atStep(1, false)
        || panel->property("extent").toInt() != resized
        || raster->mapToScene({ }).x() <= divider->mapToScene({ }).x())
        return 178;
    if (!pngFile.open(QIODevice::ReadOnly)
        || pngFile.readAll()
                != QByteArray(reinterpret_cast<const char *>(data.data()), qsizetype(data.size())))
        return 179;
    pngFile.close();
    for (int filter : { 0, 1, 2, 3, 4, -1 }) {
        controller.pngRun(filter);
        if (!resolve() || controller.point()["sample"].toInt() != 120
            || controller.png()["filter"].toInt() != filter)
            return 36;
        if (filter >= 0 && controller.point()["filter"].toInt() != filter)
            return 37;
        if (filter == 0) {
            panel = window.findChild<QObject *>("pngInspector");
            for (int step = 0; step < 6; ++step)
                if (!panel || !QMetaObject::invokeMethod(panel, "advance", Q_ARG(int, step))
                    || panel->property("stage").toInt() != step)
                    return 100;
        }
        if ((controller.point()["parts"] == selected["parts"]) != (filter == -1))
            return 38;
    }
    // A pending stream lookup cannot replace the last displayed pixel
    // with an older return link. Switch before polling the requested target.
    controller.pin(1, 1, 1);
    if (!resolve())
        return 183;
    controller.locate(int(Locate::Sequence), 0);
    if (!resolve() || controller.point()["x"].toInt() != 0 || controller.point()["y"].toInt() != 0
        || controller.breadcrumb()["x"].toInt() != 1)
        return 183;
    for (auto by : { Locate::Sequence, Locate::Token, Locate::Block, Locate::Row }) {
        controller.locate(int(by), 1);
        if (!controller.selectionPending())
            return 184;
        controller.pngRun(controller.png()["filter"].toInt() < 0 ? 4 : -1);
        if (!resolve() || !controller.point()["pinned"].toBool()
            || controller.point()["x"].toInt() != 0 || controller.point()["y"].toInt() != 0
            || controller.point()["channel"].toInt() != 1 || controller.point()["combined"].toBool()
            || controller.breadcrumb()["x"].toInt() != 1
            || controller.breadcrumb()["y"].toInt() != 1)
            return 184;
    }
    // Relative navigation must wait for the candidate's actual token,
    // even after its snapshot has enabled the rest of the workspace.
    auto *playUnit = panel->findChild<QObject *>("pngUnit");
    if (!playUnit || !playUnit->setProperty("currentIndex", 3))
        return 189;
    controller.pin(1, 1, 0);
    if (!resolve() || panel->property("frame").toInt() != 11)
        return 189;
    bool guarded = false;
    auto restored = QObject::connect(&controller, &Controller::changed, &window, [&] {
        if (!controller.busy() && controller.selectionPending()) {
            guarded = true;
            for (auto name : { "pngBack", "pngPlay", "pngStep" }) {
                auto *button = panel->findChild<QQuickItem *>(name);
                guarded &= button && !button->isEnabled();
            }
        }
    });
    controller.pngRun(4);
    bool tokenReady = resolve();
    QObject::disconnect(restored);
    if (!tokenReady || !guarded || panel->property("frame").toInt() != 11 || !pressItem("pngStep")
        || controller.point()["token"].toInt() != 13)
        return 190;
    controller.pngRun(-1);
    if (!resolve() || !playUnit->setProperty("currentIndex", 1) || !panel->setProperty("stage", 1))
        return 191;

    // Hold the worker's poll slot open for longer than a 4× interval
    // while allowing animation timers to run. The old point should remain
    // still and the accepted point should get its full animation.
    auto *speed = panel->findChild<QObject *>("pngSpeed");
    auto *playButton = panel->findChild<QQuickItem *>("pngPlay");
    if (!speed || !speed->setProperty("currentIndex", 3) || !playButton)
        return 191;
    enum class Start { WrapPixel, InitialPin, PendingPin };
    auto delayedPlayback = [&](Start start) {
        bool started = false, waiting = false, animated = false;
        QEventLoop samples;
        QElapsedTimer displayed;
        qint64 duration = -1;
        // Start timing on acceptance before pointChanged runs the QML
        // bindings. Their work is part of the playback interval.
        QObject::connect(&controller, &Controller::cursorChanged, &samples, [&] {
            if (waiting && !controller.selectionPending() && !displayed.isValid())
                displayed.start();
        });
        QObject::connect(&controller, &Controller::pointChanged, &samples, [&] {
            if (started || !controller.point()["pinned"].toBool())
                return;
            started = true;
            if (start == Start::InitialPin)
                controller.unpin();
            if (start == Start::PendingPin)
                controller.pin(0, 0, 1);
            if (!QMetaObject::invokeMethod(playButton, "clicked"))
                return;
            QEventLoop delay;
            QTimer::singleShot(225, &delay, &QEventLoop::quit);
            delay.exec();
            waiting = controller.selectionPending()
                    && panel->property("frame").toInt() == (start == Start::WrapPixel ? 3 : 0)
                    && panel->property("phase").toDouble() == 1;
        });
        // This pixel changes stages locally, without another worker reply.
        QTimer watch;
        QObject::connect(&watch, &QTimer::timeout, &samples, [&] {
            if (!displayed.isValid())
                return;
            int frame = panel->property("frame").toInt();
            if (frame == 0 && panel->property("phase").toDouble() < 1)
                animated = true;
            if (frame == 1) {
                duration = displayed.elapsed();
                samples.quit();
            }
        });
        watch.start(5);
        controller.pin(1, 1, 0);
        QTimer::singleShot(3000, &samples, &QEventLoop::quit);
        samples.exec();
        timer->setProperty("running", false);
        return waiting && animated && duration >= 120;
    };
    if (!delayedPlayback(Start::WrapPixel) || !playUnit->setProperty("currentIndex", 0))
        return 192;
    for (int filter : { -1, 4 }) {
        controller.pngRun(filter);
        if (!resolve() || controller.png()["filter"].toInt() != filter)
            return 193;
        for (auto start : { Start::InitialPin, Start::PendingPin }) {
            if (!panel->setProperty("stage", filter < 0 ? 5 : 0) || !delayedPlayback(start))
                return 194;
        }
    }
    controller.pngRun(-1);
    if (!resolve() || !speed->setProperty("currentIndex", 1))
        return 195;
    // Switching runs from a marker must resolve the original pin.
    auto returnAcrossRuns = [&](int x, int y, int channel, int byte) {
        controller.pin(x, y, channel, byte);
        if (!resolve())
            return false;
        auto sample = controller.point()["sample"];
        auto original = controller.point()["parts"];
        for (int filter : { 0, -1 }) {
            controller.locate(int(Locate::Filtered), controller.point()["marker"].toInt());
            if (!resolve() || !controller.point()["markerOnly"].toBool()
                || controller.breadcrumb().isEmpty())
                return false;
            controller.pngRun(filter);
            if (!resolve() || controller.png()["filter"].toInt() != filter)
                return false;
            auto p = controller.point();
            if (!p["pinned"].toBool() || p["markerOnly"].toBool() || p["x"].toInt() != x
                || p["y"].toInt() != y || p["channel"].toInt() != channel
                || p["byte"].toInt() != byte || p["sample"] != sample
                || !controller.breadcrumb().isEmpty() || (filter == -1 && p["parts"] != original))
                return false;
        }
        return true;
    };
    if (!returnAcrossRuns(1, 1, 2, 0))
        return 70;
    timer = window.findChild<QObject *>("pngPlayback");
    if (!timer || !timer->setProperty("running", true))
        return 39;
    controller.pngRun(4);
    controller.cancel();
    if ((timer && timer->property("running").toBool()) || !controller.point().isEmpty())
        return 40;
    auto openPng = [&](std::string_view name) {
        auto bytes = vectorBytes(name);
        if (!pngFile.open(QIODevice::WriteOnly)
            || pngFile.write(reinterpret_cast<const char *>(bytes.data()), qint64(bytes.size()))
                    != qint64(bytes.size()))
            return false;
        pngFile.close();
        controller.open(QUrl::fromLocalFile(pngFile.fileName()));
        return resolve();
    };
    // All eight bytes use distinct producers. Switching stages changes the
    // widths of the groups without changing the pin or the active byte.
    quick->resize(1030, 760);
    if (!openPng("stored-rgba16.png"))
        return 163;
    panel = window.findChild<QObject *>("pngInspector");
    controller.pin(0, 0, 3, 1);
    if (!resolve() || !panel)
        return 164;
    auto visibleByte = [&] {
        auto *strip = find(quick->contentItem(), "pngProducers");
        auto *entry = find(quick->contentItem(), "pngProducer8");
        if (!strip || !entry || !entry->isVisible() || !entry->property("highlighted").toBool()
            || controller.resolving() || controller.point()["at"].toInt() != 8)
            return false;
        auto rect = entry->mapRectToItem(strip, entry->boundingRect());
        return strip->boundingRect().contains(rect);
    };
    for (int stage : { 3, 5, 4, 3, 4, 5 }) {
        panel->setProperty("stage", stage);
        if (!untilRendered(visibleByte))
            return 165;
    }
    quick->resize(1300, 820);
    if (!untilRendered(visibleByte))
        return 166;
    controller.pngRun(0);
    if (!openPng("alpha.png") || controller.png()["filter"].toInt() != -1)
        return 157;
    panel = window.findChild<QObject *>("pngInspector");
    controller.pin(0, 0);
    if (!resolve() || !panel || !panel->setProperty("stage", 0)
        || controller.point()["stored"] != "R 255   G 0   B 0   A 128" || !pressItem("pngChannel3")
        || swatch(12) != QColor(128, 128, 128) || swatch(13) != QColor(255, 255, 255)
        || !pressItem("pngCombined"))
        return 158;
    panel->setProperty("scaleFactor", 32.0);
    panel->setProperty("stage", 1);
    auto heatColor = [&](QRgb expected) {
        return untilRendered([&] {
            auto *heat = panel->findChild<QQuickItem *>("pngHeat");
            if (!heat || controller.resolving())
                return false;
            auto at = heat->mapToScene(
                    { panel->property("ox").toDouble() + 8, panel->property("oy").toDouble() + 8 });
            return quick->grabWindow().pixel((at * quick->devicePixelRatio()).toPoint())
                    == expected;
        });
    };
    if (!heatColor(qRgb(127, 128, 128)) || !pressItem("pngUnsigned") || !heatColor(qRgb(255, 0, 0))
        || !pressItem("pngChannel3") || !heatColor(qRgb(128, 128, 128)))
        return 159;
    // At path zoom the two leaves are far apart. A single click must pan
    // to the newly selected code, in both directions.
    controller.pin(0, 0);
    if (!resolve() || !panel->setProperty("stage", 4) || !pressItem("pngFocusTree"))
        return 168;
    auto *tree = panel->findChild<HuffmanGraph *>("pngGraph");
    auto revealed = [&](int literal) {
        return untilRendered([&] {
            auto path = controller.point()["literalCode"].toString();
            return tree && tree->describe(path) == QString("Literal %1").arg(literal)
                    && tree->boundingRect().contains(tree->position(path));
        });
    };
    if (!revealed(255) || !pressItem("pngProducer2") || !revealed(0) || !pressItem("pngProducer1")
        || !revealed(255))
        return 169;
    if (!openPng("grayalpha.png"))
        return 71;
    panel = window.findChild<QObject *>("pngInspector");
    if (!panel || window.findChild<QObject *>("pngChannel")
        || window.findChild<QObject *>("pngByte"))
        return 79;
    // The latest requested region and byte survive rapid stage and focus changes.
    auto area = [&](int x, int w) {
        return QMetaObject::invokeMethod(panel, "selectArea", Q_ARG(int, x), Q_ARG(int, 0),
                                         Q_ARG(int, w), Q_ARG(int, 1));
    };
    auto sample = [&](int x, int channel, int byte, int width) {
        if (!controller.resolving() || !resolve())
            return false;
        auto p = controller.point();
        return p["pinned"].toBool() && p["x"].toInt() == x && p["channel"].toInt() == channel
                && p["byte"].toInt() == byte && p["gw"].toInt() == width
                && controller.sampleCursor()["channel"].toInt() == channel
                && controller.sampleCursor()["byte"].toInt() == byte;
    };
    if (!area(1, 1))
        return 80;
    controller.refine(1, 0);
    panel->setProperty("stage", 2);
    controller.refine(1, 1);
    panel->setProperty("stage", 1);
    if (!sample(1, 1, 1, 1))
        return 80;
    controller.refine(1, 0);
    controller.refine(0, 0);
    if (!QMetaObject::invokeMethod(panel, "move", Q_ARG(int, -1), Q_ARG(int, 0))
        || !sample(0, 0, 0, 1))
        return 81;
    if (!area(0, 2))
        return 82;
    controller.refine(0, 1);
    if (!sample(0, 0, 1, 2))
        return 82;
    pause();
    if (!click(find(quick->contentItem(), "pngByte0"))
        || !click(find(quick->contentItem(), "pngChannel1"))
        || controller.point()["at"].toInt() != 3 || controller.point()["gw"].toInt() != 2)
        return 155;
    panel->setProperty("stage", 3);
    pause();
    if (!click(find(quick->contentItem(), "pngProducer4")) || controller.point()["at"].toInt() != 4
        || controller.point()["byte"].toInt() != 1 || controller.point()["gw"].toInt() != 2)
        return 156;
    if (!pressItem("pngCompression") || controller.point()["byte"].toInt() != 1
        || controller.point()["gw"].toInt() != 2 || controller.point()["channel"].toInt() != 1
        || !pressItem("pngDecompression") || controller.point()["byte"].toInt() != 1)
        return 180;
    // The snapshot is published before its first pixel reply. Exercise
    // this exact interval without waiting for another turn of the event loop.
    for (auto control : { "pngStep", "pngBack", "pngPlay" }) {
        bool pressed = false;
        auto connection = QObject::connect(&controller, &Controller::changed, &window, [&] {
            if (!controller.busy() && controller.selectionPending() && !pressed) {
                auto *button = panel->findChild<QQuickItem *>(control);
                pressed = button && button->isEnabled()
                        && QMetaObject::invokeMethod(button, "clicked");
            }
        });
        controller.pngRun(controller.png()["filter"].toInt() < 0 ? 4 : -1);
        bool ready = resolve();
        QObject::disconnect(connection);
        if (!ready || !pressed || controller.point()["byte"].toInt() != 1
            || controller.point()["channel"].toInt() != 1 || controller.point()["combined"].toBool()
            || controller.point()["gw"].toInt() != 2)
            return 185;
    }
    controller.pngRun(-1);
    if (!resolve())
        return 185;
    if (!returnAcrossRuns(1, 0, 1, 1))
        return 71;
    auto packedSample = [&](int x, int y, int count) {
        controller.pin(x, y);
        if (!resolve())
            return false;
        auto p = controller.point();
        return p["samplesInByte"].toInt() == count
                && p["operation"].toString().contains(
                        count > 1 || p["length"].toInt() > 1 ? "shared" : "direct");
    };
    if (!openPng("overlap.png"))
        return 151;
    panel = window.findChild<QObject *>("pngInspector");
    controller.pin(8, 3);
    if (!resolve() || !panel || !panel->setProperty("stage", 3))
        return 152;
    auto producers = controller.point()["pixelBytes"].toList();
    if (producers.size() != 4 || producers[0].toMap()["token"] != producers[1].toMap()["token"]
        || producers[0].toMap()["match"] != "Match length 258 · distance 1"
        || producers[1].toMap()["symbol"] != "Length symbol 285 · distance symbol 0"
        || producers[2].toMap()["token"] == producers[1].toMap()["token"]
        || !pressItem("pngProducer519") || controller.point()["at"].toInt() != 519
        || controller.point()["x"].toInt() != 8 || controller.point()["channel"].toInt() != 3)
        return 153;
    if (!openPng("packed.png"))
        return 83;
    for (int x = 0; x < 3; ++x)
        if (!packedSample(x, 1, 3) || controller.point()["token"].toInt() != 4
            || !controller.point()["logical"].toString().contains("[43, 51)"))
            return 84;
    if (!openPng("nibbles.png") || !packedSample(0, 0, 2) || !packedSample(2, 0, 1)
        || !controller.point()["operation"].toString().contains("direct"))
        return 85;
    if (!openPng("passes.png"))
        return 42;
    if (!packedSample(0, 0, 1) || !packedSample(4, 0, 1) || !packedSample(4, 1, 5))
        return 86;
    controller.pin(2, 3);
    if (!resolve())
        return 43;
    controller.locate(int(Locate::Filtered), controller.point()["marker"].toInt());
    if (!resolve() || !controller.point()["markerOnly"].toBool()
        || controller.point()["pass"].toInt() != 7 || controller.point()["line"].toInt() != 1)
        return 44;
    panel = window.findChild<QObject *>("pngInspector");
    if (!panel || !panel->setProperty("scaleFactor", 24.0))
        return 55;
    // The first two Adam7 rows have the same final Y, but disjoint X origins.
    for (int passRow : { 0, 1 }) {
        controller.locate(int(Locate::Row), passRow);
        if (!untilRendered([&] {
                auto *surface = panel->findChild<QQuickItem *>("pngRaster");
                if (!surface || controller.resolving()
                    || !controller.point()["markerOnly"].toBool())
                    return false;
                auto frame = quick->grabWindow();
                auto dpr = quick->devicePixelRatio();
                for (int x = 0; x < 5; ++x) {
                    auto pos =
                            surface->mapToScene({ (x + .5) * 24 + panel->property("ox").toDouble(),
                                                  12 + panel->property("oy").toDouble() });
                    QPoint device(qFloor(pos.x() * dpr), qFloor(pos.y() * dpr));
                    if (!frame.valid(device)
                        || (frame.pixel(device) == 0xffffbc66) != (x == passRow * 4))
                        return false;
                }
                return true;
            }))
            return 56;
    }
    // Even with a short image and full tree controls, the image toolbar
    // must fit beside the raster in either direction.
    quick->resize(700, 660);
    controller.pin(2, 3);
    if (!resolve() || !panel->setProperty("stage", 4) || !pressItem("pngDetails"))
        return 186;
    for (int filter : { -1, 4 }) {
        controller.pngRun(filter);
        if (!resolve() || controller.png()["filter"].toInt() != filter)
            return 186;
        pause();
        auto *surface = panel->findChild<QQuickItem *>("pngRaster");
        if (!panel->property("shortImage").toBool() || !surface || !surface->isVisible())
            return 186;
        auto imageRect = surface->mapRectToScene(surface->boundingRect());
        for (auto name : { "pngImageFit", "pngImageActual", "pngImageZoomIn", "pngImageZoomOut",
                           "pngImageAdam7" }) {
            auto *button = panel->findChild<QQuickItem *>(name);
            if (!button || !button->isVisible() || !button->isEnabled()
                || imageRect.intersects(button->mapRectToScene(button->boundingRect()))
                || !quick->contentItem()->boundingRect().contains(
                        button->mapRectToScene(button->boundingRect()))
                || !click(button))
                return 187;
        }
        if (panel->property("overlay").toBool() != (filter < 0))
            return 188;
    }
    quick->resize(1300, 820);
    if (!openPng("empty-block.png"))
        return 57;
    panel = window.findChild<QObject *>("pngInspector");
    auto *unit = window.findChild<QObject *>("pngUnit");
    if (!panel || !unit || !unit->setProperty("currentIndex", 4))
        return 58;
    panel->setProperty("stage", 4);
    for (int frame : { 0, 1, 0 }) {
        if (!QMetaObject::invokeMethod(panel, "advance", Q_ARG(int, frame)) || !resolve())
            return 59;
        auto point = controller.point();
        auto *strip = panel->findChild<QQuickItem *>("pngBlockStrip");
        if (!strip || !strip->isVisible() || strip->property("count").toInt() != 2
            || panel->property("frame").toInt() != frame || point["block"].toInt() != frame + 1
            || point["blockOnly"].toBool() != (frame == 1) || !point["pinned"].toBool())
            return 60;
        if (frame == 1
            && (point.contains("x") || point.contains("sample")
                || !point["path"].toString().contains("[168, 208)")
                || !point["construction"].toString().contains("LEN")))
            return 61;
    }
    if (!openPng("overlap.png"))
        return 45;
    // The match ends midway through pixel (8, 3). The raster highlights
    // it, but the B residual belongs to the next instruction.
    panel = window.findChild<QObject *>("pngInspector");
    if (!panel || !panel->setProperty("scaleFactor", 10.0) || !panel->setProperty("stage", 3))
        return 72;
    controller.locate(int(Locate::Filtered), 260);
    if (!untilRendered([&] {
            if (controller.resolving() || controller.point()["channel"].toInt() != 2)
                return false;
            auto frame = quick->grabWindow();
            auto dpr = quick->devicePixelRatio();
            if (panel->findChild<QQuickItem *>("pngHeat"))
                return false;
            {
                auto *surface = panel->findChild<QQuickItem *>("pngRaster");
                if (!surface || !surface->isVisible())
                    return false;
                for (int x : { 7, 8, 9 }) {
                    auto pos =
                            surface->mapToScene({ (x + .5) * 10 + panel->property("ox").toDouble(),
                                                  35 + panel->property("oy").toDouble() });
                    QPoint device(qFloor(pos.x() * dpr), qFloor(pos.y() * dpr));
                    if (!frame.valid(device) || (frame.pixel(device) == 0xff35cba4) != (x < 9))
                        return false;
                }
            }
            return true;
        }))
        return 73;
    // At distance one the preceding byte can be another pixel, another
    // channel of this pixel, or the filter marker at the start of the row.
    panel->setProperty("scaleFactor", 24.0);
    panel->setProperty("cx", .5);
    auto copyArrow = [&](int x, int channel, bool arrow, bool marker) {
        controller.pin(x, 1, channel);
        return untilRendered([&] {
            auto p = controller.point();
            if (controller.resolving() || p["distance"].toInt() != 1
                || p["copyMarker"].toBool() != marker)
                return false;
            auto *caption = panel->findChild<QQuickItem *>("pngDependency");
            if (!caption || !caption->isVisible()
                || caption->property("text").toString().contains("filter marker @ 161") != marker)
                return false;
            auto frame = quick->grabWindow();
            auto dpr = quick->devicePixelRatio();
            if (panel->findChild<QQuickItem *>("pngHeat"))
                return false;
            {
                auto *surface = panel->findChild<QQuickItem *>("pngRaster");
                if (!surface || !surface->isVisible())
                    return false;
                auto origin = surface->mapToScene({ panel->property("ox").toDouble(),
                                                    panel->property("oy").toDouble() + 24 });
                bool pink = false;
                for (int i = 0; i < 48; ++i)
                    for (int j = 0; j < 24; ++j) {
                        QPoint pos(qFloor((origin.x() + i + .5) * dpr),
                                   qFloor((origin.y() + j + .5) * dpr));
                        if (!frame.valid(pos))
                            return false;
                        pink |= frame.pixel(pos) == 0xffff88bd;
                    }
                if (pink != arrow)
                    return false;
            }
            return true;
        });
    };
    if (!copyArrow(1, 0, true, false) || !copyArrow(0, 0, false, true)
        || controller.point()["at"].toInt() != 162 || controller.point().contains("copyX")
        || !copyArrow(0, 1, false, false))
        return 87;
    auto *animate = panel->findChild<QObject *>("pngAnimate");
    QPointer<QObject> copy = panel->findChild<QObject *>("pngCopyTimer");
    if (!animate || !copy || !QMetaObject::invokeMethod(animate, "clicked") || !untilRendered([&] {
            return !controller.resolving()
                    && controller.point()["at"] == controller.point()["begin"];
        }))
        return 94;
    panel->setProperty("stage", 1);
    pause();
    if (copy && copy->property("running").toBool())
        return 95;
    controller.pin(39, 3, 3);
    if (!resolve() || controller.point()["distance"].toInt() != 1)
        return 46;
    auto first = controller.point()["parts"].toList().front().toMap()["at"].toInt();
    window.setProperty("showBytes", true);
    if (!narrowFileView())
        return 47;
    controller.hit(false, first / 64, first / 8 % 8, first % 8);
    if (!resolve() || controller.point()["at"].toInt() != 518)
        return 48;
    window.setProperty("showBytes", false);
    pause();
    panel = window.findChild<QObject *>("pngInspector");
    if (!panel || !QMetaObject::invokeMethod(panel, "back") || !resolve()
        || controller.point()["x"].toInt() != 39 || controller.point()["y"].toInt() != 3
        || controller.point()["channel"].toInt() != 3 || !controller.breadcrumb().isEmpty())
        return 49;

    // Fixed zlib fixture, 128 x 400 grayscale. The first 320 rows are
    // zero, then 80 rows repeat a filter marker followed by 128 bytes of 0x55.
    // Both matches have full history, first distance one and then 129.
    auto historyPng = QByteArray::fromBase64(
            "iVBORw0KGgoAAAANSUhEUgAAAIAAAAGQCAAAAABD9Dc4AAAAbElEQVR4nO3OMQEAAAwCIEuuf5XF"
            "8BASkAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAADzrkxAQEBAQEBAQEBA"
            "QEBAQEBAQEBAQEBAQEBAQEBAQEBAQEBAQEBAQKAeeLn9SMSSqs97AAAAAElFTkSuQmCC");
    if (!pngFile.open(QIODevice::WriteOnly) || pngFile.write(historyPng) != historyPng.size())
        return 106;
    pngFile.close();
    controller.open(QUrl::fromLocalFile(pngFile.fileName()));
    if (!resolve())
        return 107;
    panel = window.findChild<QObject *>("pngInspector");
    panel->setProperty("stage", 3);
    for (int y : { 270, 350 }) {
        controller.pin(55, y);
        if (!untilRendered([&] {
                auto *list = panel->findChild<QQuickItem *>("pngHistory");
                auto *cell = find(quick->contentItem(), "pngHistorySource");
                auto *source = panel->findChild<QQuickItem *>("pngSourceMark");
                auto *out = panel->findChild<QQuickItem *>("pngOutputMark");
                if (controller.resolving() || !list || !cell || !source || !out
                    || controller.point()["distance"].toInt() != (y == 270 ? 1 : 129)
                    || list->property("count").toInt() != 32768)
                    return false;
                auto x = cell->mapToItem(list, QPointF()).x();
                auto frame = quick->grabWindow();
                auto color = [&](QQuickItem *mark) {
                    auto pos = mark->mapToScene(mark->boundingRect().center())
                            * quick->devicePixelRatio();
                    return frame.pixel(pos.toPoint());
                };
                return x >= -1 && x + cell->width() <= list->width() + 1
                        && color(source) == 0xffff88bd && color(out) == 0xff76ffe2;
            }))
            return 108;
    }
    // This fixture uses dynamic codes, including a real match distance.
    panel->setProperty("stage", 4);
    pause();
    auto *dynamicGraph = panel->findChild<HuffmanGraph *>("pngGraph");
    auto *alphabet = panel->findChild<QQuickItem *>("pngAlphabet");
    if (!dynamicGraph || !alphabet || controller.point()["blockType"] != "Dynamic"
        || !alphabet->setProperty("currentIndex", 1)
        || dynamicGraph->property("selected") != controller.point()["distanceCode"]
        || !dynamicGraph->describe(dynamicGraph->property("selected").toString())
                    .startsWith("Distance ")
        || !alphabet->setProperty("currentIndex", 2) || !dynamicGraph->isVisible()
        || !dynamicGraph->property("selected").toString().isEmpty())
        return 139;
    for (const auto &word : controller.codebook(0))
        if (!word.isEmpty() && !dynamicGraph->describe(word).startsWith("Code length "))
            return 140;
    QPointer<QObject> oldWalk = panel->findChild<QObject *>("pngTraversal");
    if (!alphabet->setProperty("currentIndex", 0)
        || !click(panel->findChild<QQuickItem *>("pngBitPlay")) || !oldWalk
        || !oldWalk->property("running").toBool())
        return 141;
    // Four different colors meet at each tile boundary. Check the actual
    // rendered raster before and after a pan, including a resized viewport.
    QImage pattern(1280, 960, QImage::Format_RGB32);
    for (int y = 0; y < pattern.height(); ++y)
        for (int x = 0; x < pattern.width(); ++x)
            pattern.setPixel(x, y, qRgb((x & 1) * 255, (y & 1) * 255, 170));
    auto path = directory.filePath("adjacent.png");
    if (!pattern.save(path))
        return 50;
    quick->resize(2050, 1200);
    controller.open(QUrl::fromLocalFile(path));
    if (!resolve() || (oldWalk && oldWalk->property("running").toBool()))
        return 51;
    panel = window.findChild<QObject *>("pngInspector");
    if (!panel || !panel->setProperty("scaleFactor", 1.0))
        return 52;
    auto rendered = [&] {
        if (controller.resolving())
            return false;
        auto *surface = panel->findChild<QQuickItem *>("pngRaster");
        auto point = controller.point();
        if (!surface || point["tw"].toInt() <= 512 || point["th"].toInt() <= 512
            || point["step"].toInt() != 1 || point["tx"].toInt() != -panel->property("ox").toInt()
            || point["ty"].toInt() != -panel->property("oy").toInt())
            return false;
        auto frame = quick->grabWindow();
        auto dpr = quick->devicePixelRatio();
        for (int j : { 511, 512 })
            for (int i : { 511, 512 }) {
                int x = point["tx"].toInt() + i;
                int y = point["ty"].toInt() + j;
                auto pos = surface->mapToScene({ x + .5 + panel->property("ox").toDouble(),
                                                 y + .5 + panel->property("oy").toDouble() });
                QPoint device(qFloor(pos.x() * dpr), qFloor(pos.y() * dpr));
                if (!frame.valid(device) || frame.pixel(device) != pattern.pixel(x, y))
                    return false;
            }
        return true;
    };
    if (!untilRendered(rendered))
        return 53;
    auto tx = controller.point()["tx"];
    panel->setProperty("cx", 712);
    panel->setProperty("cy", 552);
    quick->resize(1910, 1130);
    if (!untilRendered([&] { return controller.point()["tx"] != tx && rendered(); }))
        return 54;
    // Escape while a multi-tile pan is pending must still deliver this frame,
    // even if the same bounds are requested again by the debounce timer.
    controller.pin(712, 552);
    if (!resolve())
        return 62;
    panel->setProperty("cx", 550);
    if (!QMetaObject::invokeMethod(panel, "refresh") || !controller.resolving())
        return 63;
    controller.unpin();
    if (!untilRendered(rendered) || controller.point()["pinned"].toBool())
        return 64;

    unit = panel->findChild<QObject *>("pngUnit");
    if (!unit || !unit->setProperty("currentIndex", 1))
        return 65;
    auto visible = [&](int x, int y) {
        auto *surface = panel->findChild<QQuickItem *>("pngRaster");
        const auto point = controller.point();
        double sx = panel->property("ox").toDouble() + x;
        double sy = panel->property("oy").toDouble() + y;
        return surface && !controller.resolving() && point["pinned"].toBool()
                && point["x"].toInt() == x && point["y"].toInt() == y && sx >= 0
                && sx + 1 <= surface->width() && sy >= 0 && sy + 1 <= surface->height()
                && x >= point["tx"].toInt() && x < point["tx"].toInt() + point["tw"].toInt()
                && y >= point["ty"].toInt() && y < point["ty"].toInt() + point["th"].toInt();
    };
    if (!QMetaObject::invokeMethod(panel, "advance", Q_ARG(int, 0))
        || !untilRendered([&] { return visible(0, 0); }))
        return 66;
    if (panel->property("stage").toInt() != 5)
        return 96;
    // An ordinary manual pan can move the pin out of view. A subsequent
    // history jump, even to the same coordinate, must bring it back.
    panel->setProperty("cx", 720);
    panel->setProperty("cy", 552);
    if (!untilRendered([&] {
            return !controller.resolving() && controller.point()["tx"].toInt() > 0
                    && panel->property("ox").toDouble() < 0;
        }))
        return 67;
    for (auto mode : { "pngCompression", "pngDecompression" }) {
        if (!pressItem(mode) || panel->property("cx").toInt() != 720
            || panel->property("cy").toInt() != 552 || panel->property("zoom").toDouble() != 1
            || controller.point()["tx"].toInt() <= 0 || !controller.point()["pinned"].toBool())
            return 181;
    }
    controller.locate(int(Locate::Filtered), 1);
    if (!untilRendered([&] { return visible(0, 0); }))
        return 68;
    controller.hit(true, (1280 * 200 * 3 - 1) / 8, 7);
    if (!untilRendered([&] { return visible(1279, 199); }))
        return 69;
    // A tile refresh changes the point map without changing the instruction.
    // Opening details or panning must preserve independent technical navigation.
    quick->resize(1300, 820);
    controller.pin(640, 480);
    if (!resolve())
        return 109;
    auto *details = panel->findChild<QQuickItem *>("pngDetails");
    for (int stage : { 4, 5 }) {
        panel->setProperty("stage", stage);
        pause();
        auto *diagram = panel->findChild<QQuickItem *>(names[stage]);
        auto *graph = panel->findChild<HuffmanGraph *>("pngGraph");
        QString property = stage == 4 ? "prefix" : "position";
        if (!diagram || !details)
            return 110;
        QPointF center;
        if (stage == 4) {
            auto leaf = controller.point()["literalCode"].toString();
            if (!graph || !gesture(graph, graph->position(leaf), { }, true))
                return 111;
            graph->zoomBy(1.25);
            if (!gesture(graph, { 120, 70 }, { 85, 0 }, false, Qt::MiddleButton))
                return 133;
            center = graph->center();
        } else if (!click(find(diagram, "pngBit1_0")))
            return 112;
        auto before = diagram->property(property.toLatin1()).toString();
        auto top = controller.point()["ty"];
        if (before.isEmpty() || !click(details) || !untilRendered([&] {
                return !controller.resolving() && controller.point()["ty"] != top;
            }))
            return 113;
        auto left = controller.point()["tx"];
        panel->setProperty("cx", stage == 4 ? 400 : 800);
        if (!untilRendered(
                    [&] { return !controller.resolving() && controller.point()["tx"] != left; })
            || diagram->property(property.toLatin1()).toString() != before
            || (stage == 4
                && (!diagram->property("inspecting").toBool() || !qFuzzyCompare(graph->zoom(), 2.)
                    || graph->center() != center))
            || !click(details))
            return 114;
        pause();
    }
    // QOI uses the same raster, stage buttons and timeline, with an independent trace.
    quick->resize(1300, 820);
    auto mixed = QUrl::fromLocalFile(directory.filePath("mixed.qoi"));
    controller.open(mixed);
    if (!resolve() || !untilRendered([&] { return find(quick->contentItem(), "qoiByte14"); }))
        return 200;
    panel = window.findChild<QObject *>("pngInspector");
    raster = window.findChild<QQuickItem *>("pngRaster");
    if (!panel || !raster || panel->property("stage").toInt() != 4
        || !controller.imageInfo()["qoi"].toBool())
        return 201;
    auto qoiClick = [&](int x) {
        auto z = panel->property("zoom").toDouble();
        return gesture(raster,
                       { panel->property("ox").toDouble() + (x + .5) * z,
                         panel->property("oy").toDouble() + .5 * z })
                && controller.point()["x"].toInt() == x;
    };
    if (!qoiClick(6) || controller.point()["read"].toInt() != 12 || !pressItem("pngStage2")
        || !pressItem("qoiFollow") || controller.point()["x"].toInt() != 0
        || !pressItem("pngStage3") || !pressItem("pngReturn")
        || controller.point()["x"].toInt() != 6 || panel->property("stage").toInt() != 2)
        return 202;
    if (!pressItem("pngStage3") || !pressItem("qoiSlot12") || controller.point()["x"].toInt() != 6
        || !pressItem("qoiSlotSource") || controller.point()["x"].toInt() != 0
        || !pressItem("pngReturn") || !pressItem("qoiAfter") || !pressItem("qoiSlot12"))
        return 203;
    auto *slot = find(quick->contentItem(), "qoiSlotDetail");
    if (!slot || !slot->property("text").toString().contains("(6, 0)"))
        return 204;
    if (!qoiClick(4) || !controller.point()["operation"].toString().contains("2 of 3")
        || !pressItem("pngStage0") || !pressItem("qoiBit22_7")
        || !window.property("showBytes").toBool()
        || !untilRendered([&] { return find(quick->contentItem(), "pngFocusedBit"); }))
        return 205;
    if (!pressItem("pngFocusedBit") || window.property("showBytes").toBool()
        || controller.point()["x"].toInt() != 3 || controller.point()["length"].toInt() != 3)
        return 206;
    auto mask = [&](int at) {
        auto *model = controller.output();
        auto cells = model->index(at / 8, 0).data(Qt::UserRole).toList();
        return cells.value(at % 8).toMap()["mask"].toInt();
    };
    for (int at = 0; at < 28; ++at)
        if (mask(at) != (at >= 12 && at < 24 ? 255 : 0))
            return 207;
    if (!pressItem("pngReturn") || controller.point()["x"].toInt() != 4 || !pressItem("qoiMarker")
        || controller.point()["pinned"].toBool() || !controller.detail().contains("no pixel link")
        || !pressItem("pngFileView") || !pressItem("pngReturn")
        || controller.point()["x"].toInt() != 4)
        return 208;
    unit = panel->findChild<QObject *>("pngUnit");
    auto changeUnit = [&](int i) {
        return unit && unit->setProperty("currentIndex", i)
                && QMetaObject::invokeMethod(unit, "activated", Q_ARG(int, i));
    };
    if (!changeUnit(1) || !pressItem("pngStep") || controller.point()["x"].toInt() != 5
        || !pressItem("pngBack") || controller.point()["x"].toInt() != 4 || !changeUnit(2)
        || !pressItem("pngStep") || controller.point()["x"].toInt() != 6 || !pressItem("pngBack")
        || controller.point()["x"].toInt() != 3 || !changeUnit(0))
        return 209;
    if (!pressItem("pngStage4") || !pressItem("pngChannel3") || swatch(12) != QColor(40, 40, 40)
        || !pressItem("pngCompression") || controller.imageInfo()["filter"].toInt() != 0
        || !controller.imageInfo()["comparison"].toString().contains("Verified")
        || controller.point()["x"].toInt() != 3 || panel->property("stage").toInt() != 0)
        return 210;
    quick->resize(700, 660);
    for (int i = 0; i < 5; ++i) {
        if (!pressItem("pngStage" + QString::number(i)) || !untilRendered([&] {
                auto *visual = panel->findChild<QQuickItem *>("pngVisualization");
                return visual && visual->height() > 100 && raster->height() > 40
                        && visual->mapToScene({ }).y() > raster->mapToScene({ }).y()
                        && panel->property("stage").toInt() == i && !quick->grabWindow().isNull();
            }))
            return 211;
    }
    auto scale = panel->property("zoom");
    auto split = panel->property("split");
    for (int i = 0; i < 7; ++i)
        controller.pngRun(i % 2 ? 0 : -1);
    if (!resolve() || !untilRendered([&] {
            return panel->property("zoom") == scale && panel->property("split") == split;
        })
        || controller.point()["x"].toInt() != 3 || controller.imageInfo()["filter"].toInt() != -1)
        return 212;
    controller.pngRun(0);
    controller.cancel();
    controller.open(mixed);
    quick->resize(1300, 820);
    if (!resolve() || !controller.imageInfo()["qoi"].toBool()
        || controller.point()["x"].toInt() != 0 || controller.imageInfo()["filter"].toInt() != -1)
        return 213;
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
