#ifndef DACOVIEWER_MODELS_H
#define DACOVIEWER_MODELS_H
#include "worker.h"
#include <QAbstractItemModel>
#include <QSet>
#include <map>
namespace dacoviewer {
class Structure final : public QAbstractItemModel
{
    Q_OBJECT
public:
    using QAbstractItemModel::QAbstractItemModel;
    void reset(Snapshot snapshot);
    QModelIndex index(int row, int column, const QModelIndex &parent = { }) const override;
    QModelIndex parent(const QModelIndex &child) const override;
    int rowCount(const QModelIndex &parent = { }) const override;
    int columnCount(const QModelIndex &parent = { }) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    Q_INVOKABLE QModelIndex locate(QString id) const;

private:
    bool owns(const QModelIndex &index) const;
    quintptr nodeId(const QModelIndex &index) const { return index.internalId() - m_baseId; }
    quintptr m_baseId = 0;
    Snapshot m_snapshot;
    std::vector<std::vector<size_t>> m_children;
    std::vector<int> m_rows;
};
class ByteRows final : public QAbstractListModel
{
    Q_OBJECT
public:
    explicit ByteRows(bool decoded = false) : m_decoded(decoded) { }
    void reset(Offset generation, Offset size, Snapshot snapshot = { });
    void accept(PageReply reply);
    void retryPages();
    void select(const Node *node);
    void fragments(std::vector<Range> spans);
    int rowCount(const QModelIndex &parent = { }) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    int reveal(Offset at);
    Offset offset(int row, int column) const;
signals:
    void missing(quint64 generation, quint64 offset) const;

private:
    void refresh();
    bool m_decoded;
    Offset m_size = 0, m_generation = 0, m_base = 0;
    Snapshot m_snapshot;
    std::map<Offset, Bytes> m_cache;
    mutable QSet<quint64> m_requested;
    std::vector<Range> m_fragments;
    const Node *m_selection = nullptr;
};
} // namespace dacoviewer
#endif
