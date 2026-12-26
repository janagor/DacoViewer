#include "models.h"
#include <QAbstractItemModelTester>
#include <QSignalSpy>
#include <QCoreApplication>

using namespace dacoviewer;
int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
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
    tree.reset({ });
    input.reset(3, 0);
    return 0;
}
