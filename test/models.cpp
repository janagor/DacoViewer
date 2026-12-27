#include "controller.h"
#include "huffmantree.h"
#ifdef DACOVIEWER_CODEC
#  include "vectors.h"
#endif
#include <QFile>
#include <QFileInfo>
#include "models.h"
#include <QAbstractItemModelTester>
#include <QSignalSpy>
#include <QCoreApplication>

using namespace dacoviewer;
int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    auto single = HuffmanTree::build({ "", "0" });
    if (single.nodes.size() != 2 || single.index("1") != -1 || single.nodes[1].symbol != 1
        || single.nodes[0].x != single.nodes[1].x || !HuffmanTree::build({ }).nodes.empty()
        || !HuffmanTree::build({ "01", "0" }).nodes.empty()
        || !HuffmanTree::build({ QString(16, '0') }).nodes.empty())
        return 80;
    auto sparse = HuffmanTree::build({ "10", "", "000", "01", QString(15, '1') });
    if (sparse.depth != 15 || sparse.nodes.front().count != 4
        || sparse.nodes[sparse.index("000")].x != 0 || sparse.nodes[sparse.index("10")].x != 2
        || sparse.nodes[sparse.index("0")].x != .5 || sparse.index("001") != -1)
        return 81;
    const auto left = sparse.index("0");
    sparse.nodes[left].collapsed = true;
    sparse.move(left, -8);
    if (!sparse.nodes[sparse.index("000")].hidden || sparse.nodes[sparse.index("01")].x != -7
        || sparse.nodes[sparse.index("10")].x != 2 || sparse.left != -7.5)
        return 82;
    sparse.reset();
    if (sparse.left != 0 || sparse.nodes[sparse.index("000")].hidden)
        return 83;
    Structure tree;
    ByteRows input;
    QAbstractItemModelTester treeTest(&tree, QAbstractItemModelTester::FailureReportingMode::Fatal);
    QAbstractItemModelTester pageTest(&input,
                                      QAbstractItemModelTester::FailureReportingMode::Fatal);
    auto snapshot = std::make_shared<Analysis>();
    snapshot->add({ 0, 0, Kind::Scope, "Header", { 0, 32 } }, { });
    snapshot->add({ 0, 1, Kind::Field, "Method", { 0, 4 } }, { });
    tree.reset(snapshot);
    if (tree.locate("2").parent() != tree.index(0, 0) || tree.index(-1, 0).isValid())
        return 1;
    input.reset(2, 9);
    auto foreign = input.index(0);
    auto stale = tree.index(0, 0);
    Structure other;
    other.reset(snapshot);
    for (auto index : { foreign, other.index(0, 0) }) {
        if (tree.data(index, Qt::DisplayRole).isValid() || tree.parent(index).isValid()
            || tree.rowCount(index) || tree.columnCount(index) || tree.index(0, 0, index).isValid())
            return 23;
    }
    if (input.data(stale, Qt::UserRole).isValid())
        return 24;
    auto staleChild = tree.locate("2");
    auto replacement = std::make_shared<Analysis>(*snapshot);
    replacement->nodes[0].label = "Replacement";
    tree.reset(replacement);
    if (tree.data(stale, Qt::UserRole).isValid() || tree.rowCount(stale)
        || tree.parent(staleChild).isValid() || tree.data(staleChild, Qt::DisplayRole).isValid()
        || tree.locate("2").parent() != tree.index(0, 0)
        || tree.data(tree.index(0, 0), Qt::DisplayRole).toString() != "Replacement")
        return 33;
    QSignalSpy updates(&input, &ByteRows::dataChanged);
    input.accept({ 1, 0, Bytes(9) });
    if (!updates.empty())
        return 2;
    input.accept({ 2, 0, Bytes(9) });
    if (updates.size() != 1)
        return 3;
    input.select(&snapshot->nodes.back());
    auto first = input.data(input.index(0), Qt::UserRole).toList().first().toMap();
    if (first["mask"].toInt() != 240)
        return 4;
    input.fragments({ { 1, 4 }, { 8, 10 } });
    auto split = input.data(input.index(0), Qt::UserRole).toList();
    if (split[0].toMap()["mask"].toInt() != 14 || split[1].toMap()["mask"].toInt() != 3)
        return 37;
    input.reset(3, 9);
    if (input.data(input.index(0), Qt::UserRole).toList()[1].toMap()["mask"].toInt() != 0)
        return 38;
    tree.reset({ });
    input.reset(3, 0);
    if (tree.parent(stale).isValid() || tree.data(stale, Qt::UserRole).isValid()
        || tree.rowCount(stale) || input.data(foreign, Qt::DisplayRole).isValid())
        return 25;
    ByteRows scrolling;
    scrolling.reset(1, 1ULL << 30);
    QSignalSpy missing(&scrolling, &ByteRows::missing);
    QSignalSpy refresh(&scrolling, &ByteRows::dataChanged);
    for (int i = 0; i < 5; ++i)
        scrolling.data(scrolling.index(i * 8192), Qt::UserRole);
    if (missing.size() != 4 || scrolling.reveal(1ULL << 27) != 0)
        return 20;
    scrolling.accept({ 1, 0, Bytes(65536) });
    if (refresh.size() != 1)
        return 21;
    scrolling.data(scrolling.index(0), Qt::UserRole);
    if (missing.size() != 5)
        return 22;
    Candidate unavailable{ Format::Zlib, 4096 };
    if (!candidateSummary(unavailable).contains("Unavailable")
        || candidateSummary(unavailable).contains("framing bits"))
        return 26;
    unavailable.status = Status::Complete;
    unavailable.partial = true;
    unavailable.unknown = 32;
    if (!candidateSummary(unavailable).contains("partial, 32 unknown bits"))
        return 27;
    Controller controller;
    auto path = QStringLiteral("controller-測試.drl");
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return 5;
    file.write(QByteArray::fromHex(
            "44524c3100000000010400000002000000f1080d9b8141ff000000000000000000000000"));
    file.close();
    controller.open(QUrl::fromLocalFile(QFileInfo(file).absoluteFilePath()));
    QSignalSpy change(&controller, &Controller::changed);
    while (controller.busy())
        if (!change.wait(3000))
            return 6;
    if (controller.wireStats()["bins"].toList().size() != 256)
        return 16;
    auto oldIndex = controller.structure()->index(0, 0);
    controller.reopen();
    while (controller.busy())
        if (!change.wait(3000))
            return 34;
    controller.choose("2");
    controller.chooseIndex(oldIndex);
    if (controller.selectedId() != "2")
        return 35;
    controller.chooseIndex(controller.structure()->index(0, 0));
    if (controller.selectedId() != "1")
        return 36;
    if (controller.canCompare()) {
        controller.compare();
        while (controller.busy())
            if (!change.wait(3000))
                return 18;
        if (controller.experiments().size() != 4)
            return 19;
    }
    controller.packet(0);
    if (controller.packetIndex() != 0)
        return 17;
    controller.hit(false, 2, 5);
    if (!controller.detail().contains("Repeat"))
        return 7;
    controller.hit(false, 0, 1);
    if (!controller.detail().contains("Signature"))
        return 8;
    if (controller.output()->rowCount()) {
        controller.hit(true, 0, 2);
        if (!controller.detail().contains("Verified"))
            return 9;
    }
    QSignalSpy scroll(&controller, &Controller::scroll);
    for (auto offset : { "08", "016", "0x10", "0X08" })
        controller.seek(offset);
    if (scroll.size() != 4 || scroll.at(0).at(0).toInt() != 1 || scroll.at(1).at(0).toInt() != 2
        || scroll.at(2).at(0).toInt() != 2 || scroll.at(3).at(0).toInt() != 1)
        return 28;
    for (auto offset : { "010", "08", "0xa" }) {
        controller.replay(offset);
        if (!controller.busy())
            return 29;
        while (controller.busy())
            if (!change.wait(3000))
                return 30;
        controller.hit(false, 1, 0);
        if (controller.detail().contains("Tag") != (QString(offset) == "08"))
            return 31;
    }
    if (!file.open(QIODevice::WriteOnly) || !file.resize(1LL << 33))
        return 10;
    file.close();
    controller.reopen();
    while (controller.busy())
        if (!change.wait(3000))
            return 11;
    controller.choose("1");
    controller.replay("33554432");
    if (controller.busy() || controller.selectedId() != "1")
        return 32;
    controller.seek("8589934591");
    if (!controller.summary().contains("Raw"))
        return 12;
    if (!file.open(QIODevice::WriteOnly))
        return 13;
    file.write("DRL1");
    file.close();
    controller.reopen();
    while (controller.busy())
        if (!change.wait(3000))
            return 14;
    if (!controller.failed())
        return 15;
#ifdef DACOVIEWER_CODEC
    {
        if (!file.open(QIODevice::WriteOnly))
            return 39;
        auto worked = vectorBytes("worked.png");
        file.write(reinterpret_cast<const char *>(worked.data()), qint64(worked.size()));
        file.close();
        controller.reopen();
        while (controller.busy())
            if (!change.wait(3000))
                return 40;
        QSignalSpy details(&controller, &Controller::pointChanged);
        controller.pin(0, 0);
        controller.pin(1, 1);
        while (controller.resolving())
            if (!details.wait(3000))
                return 41;
        if (controller.point()["sample"].toInt() != 120
            || controller.point()["parts"].toList().size() != 2)
            return 42;
        auto point = controller.point();
        auto grid = point["grid"].toList();
        auto bits = point["bitGroups"].toList();
        if (grid.size() != 25 || grid[12].toMap()["value"].toInt() != 120
            || grid[13].toMap()["valid"].toBool() || point["literalCode"] != "00111010"
            || bits.size() < 4 || bits[1].toMap()["file"] != "210"
            || bits[2].toMap()["file"] != "223" || bits[1].toMap()["bits"] != "00111"
            || bits[2].toMap()["bits"] != "010" || controller.historyBins().size() != 11)
            return 52;
        auto words = controller.codebook(1);
        auto fixed = HuffmanTree::build(words);
        auto codes = controller.codes(1, "");
        if (words.size() != 288 || fixed.nodes.size() != 575 || fixed.nodes.front().count != 288
            || codes.size() != 288 || words[256] != "0000000" || words[287] != "11000111"
            || controller.codebook(2).size() != 32 || !controller.codebook(0).isEmpty())
            return 84;
        for (int i = 0; i < 288; ++i) {
            auto at = fixed.index(words[i]);
            if (at < 0 || fixed.nodes[at].symbol != i
                || codes[i] != QString::number(i) + " · " + words[i])
                return 85;
            while (at > 0) {
                const auto &node = fixed.nodes[at];
                const auto &parent = fixed.nodes[node.parent];
                if ((node.x > parent.x) != node.prefix.endsWith('1')
                    || node.prefix.chopped(1) != parent.prefix)
                    return 86;
                at = node.parent;
            }
        }
        controller.rowWindow(10);
        while (controller.resolving())
            if (!details.wait(3000))
                return 53;
        if (controller.point()["scan"].toList().size() != 4
            || controller.point()["at"].toInt() != 11)
            return 54;
        controller.rowWindow(-1);
        controller.hit(false, 27, 7, 0);
        while (controller.resolving())
            if (!details.wait(3000))
                return 43;
        if (controller.point()["at"].toInt() != 11)
            return 44;
        auto mask = [&](int offset) {
            auto *model = controller.input();
            auto cells = model->index(offset / 8, 0).data(Qt::UserRole).toList();
            return cells.value(offset % 8).toMap()["mask"].toInt();
        };
        auto link = controller.pngLink("249", 3);
        if (link["bit"].toInt() != 3 || controller.point()["pinned"].toBool()
            || !controller.detail().contains("End of block") || mask(249) != 0xf8 || mask(210)
            || mask(223) || controller.breadcrumb().isEmpty())
            return 56;
        controller.locate(int(Locate::Filtered), 7);
        while (controller.resolving())
            if (!details.wait(3000))
                return 45;
        if (!controller.point()["markerOnly"].toBool())
            return 46;
        controller.pin(0, 1);
        controller.cancel();
        QCoreApplication::processEvents();
        if (!controller.point().isEmpty() || controller.resolving())
            return 47;
        auto fragmented = fragmentedPng(65534);
        if (!file.open(QIODevice::WriteOnly))
            return 48;
        file.write(reinterpret_cast<const char *>(fragmented.data()), qint64(fragmented.size()));
        file.close();
        controller.open(QUrl::fromLocalFile(file.fileName()));
        while (controller.busy())
            if (!change.wait(10000))
                return 49;
        constexpr int last = 41 + 13 * (65534 - 5);
        auto click = [&](int offset) {
            controller.hit(false, offset / 8, offset % 8, 4);
            while (controller.resolving())
                if (!details.wait(5000))
                    return false;
            return true;
        };
        if (!click(last) || !controller.selectedId().isEmpty()
            || controller.point()["x"].toInt() != 65521 || !controller.point()["pinned"].toBool())
            return 50;
        if (controller.chunks().size() != 1
            || controller.chunks().front().toMap()["file"].toInt() != last - 8)
            return 55;
        if (!click(last + 1) || !controller.detail().contains("Outside IDAT payload"))
            return 51;
    }
#endif
    file.remove();
    return 0;
}
