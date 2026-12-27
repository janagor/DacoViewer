#include "models.h"
#include <algorithm>
namespace dacoviewer {
void Structure::reset(Snapshot snapshot)
{
    beginResetModel();
    // Node numbers restart at one on every snapshot. Give the replacement
    // a fresh range of Qt identities so queued clicks cannot alias it.
    m_baseId += m_rows.size();
    m_snapshot = std::move(snapshot);
    const auto count = m_snapshot ? m_snapshot->nodes.size() : 0;
    m_children.clear();
    m_children.resize(count + 1);
    m_rows.resize(count + 1);
    if (m_snapshot)
        for (const auto &node : m_snapshot->nodes) {
            auto &list = m_children.at(node.parent);
            m_rows.at(node.id) = int(list.size());
            list.push_back(node.id);
        }
    endResetModel();
}
bool Structure::owns(const QModelIndex &index) const
{
    const auto id = nodeId(index);
    return m_snapshot && index.isValid() && index.model() == this && index.column() == 0 && id
            && id <= m_snapshot->nodes.size() && id < m_rows.size() && m_rows[id] == index.row();
}
int Structure::columnCount(const QModelIndex &parent) const
{
    return !parent.isValid() || owns(parent) ? 1 : 0;
}
QModelIndex Structure::index(int row, int column, const QModelIndex &parent) const
{
    if (!hasIndex(row, column, parent))
        return { };
    auto id = m_children[parent.isValid() ? nodeId(parent) : 0][size_t(row)];
    return createIndex(row, column, m_baseId + id);
}
QModelIndex Structure::parent(const QModelIndex &child) const
{
    if (!owns(child))
        return { };
    auto parent = m_snapshot->nodes[nodeId(child) - 1].parent;
    return parent ? createIndex(m_rows[parent], 0, m_baseId + quintptr(parent)) : QModelIndex{ };
}
int Structure::rowCount(const QModelIndex &parent) const
{
    if (!m_snapshot || (parent.isValid() && !owns(parent)))
        return 0;
    return int(m_children[parent.isValid() ? nodeId(parent) : 0].size());
}
QVariant Structure::data(const QModelIndex &index, int role) const
{
    if (!owns(index))
        return { };
    const auto &node = m_snapshot->nodes[nodeId(index) - 1];
    if (role == Qt::DisplayRole)
        return QString::fromUtf8(node.label.data(), qsizetype(node.label.size()));
    if (role == Qt::UserRole)
        return QString::number(node.id);
    return { };
}
QHash<int, QByteArray> Structure::roleNames() const
{
    return { { Qt::DisplayRole, "display" }, { Qt::UserRole, "nodeId" } };
}
QModelIndex Structure::locate(QString id) const
{
    auto key = id.toULongLong();
    return key && key < m_rows.size() ? createIndex(m_rows[key], 0, m_baseId + quintptr(key))
                                      : QModelIndex{ };
}
namespace {
constexpr int columns = 8;
constexpr Offset window = 1ULL << 26;
constexpr Offset pageSize = 65536;
} // namespace
void ByteRows::reset(Offset generation, Offset size, Snapshot snapshot)
{
    beginResetModel();
    m_generation = generation;
    m_size = size;
    m_base = 0;
    m_snapshot = std::move(snapshot);
    m_selection = nullptr;
    m_fragments.clear();
    m_cache.clear();
    m_requested.clear();
    endResetModel();
}
void ByteRows::accept(PageReply reply)
{
    if (reply.generation != m_generation)
        return;
    const bool saturated = m_requested.size() >= 4;
    m_requested.remove(reply.offset);
    if (m_cache.size() >= 8)
        m_cache.erase(m_cache.begin());
    m_cache.insert_or_assign(reply.offset, std::move(reply.data));
    // A scroll may have reached a missing page while all request slots
    // were in use. Let visible delegates retry as soon as one is free.
    if (saturated) {
        refresh();
        return;
    }
    if (reply.offset >= m_base && reply.offset - m_base < window) {
        auto first = int((reply.offset - m_base) / columns);
        if (first < rowCount())
            emit dataChanged(index(first),
                             index(std::min(rowCount() - 1, first + int(pageSize / columns) - 1)));
    }
}
int ByteRows::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int((std::min(window, m_size - m_base) + columns - 1) / columns);
}
Offset ByteRows::offset(int row, int column) const
{
    return m_base + Offset(row) * columns + Offset(column);
}
QVariant ByteRows::data(const QModelIndex &item, int role) const
{
    if (!item.isValid() || item.model() != this || item.column() != 0 || item.row() >= rowCount())
        return { };
    auto start = offset(item.row(), 0);
    if (role == Qt::DisplayRole)
        return QString::number(start, 16).rightJustified(8, '0').toUpper();
    if (role != Qt::UserRole)
        return { };
    auto base = start - start % pageSize;
    auto page = m_cache.find(base);
    if (!m_decoded && page == m_cache.end() && !m_requested.contains(base)
        && m_requested.size() < 4) {
        m_requested.insert(base);
        emit missing(m_generation, base);
    }
    QVariantList cells;
    for (Offset at = start; at < start + columns && at < m_size; ++at) {
        int value = -1;
        if (m_decoded && m_snapshot && at < m_snapshot->preview.size())
            value = std::to_integer<int>(m_snapshot->preview[size_t(at)]);
        if (page != m_cache.end() && at - base < page->second.size())
            value = std::to_integer<int>(page->second[size_t(at - base)]);
        unsigned mask = 0;
        if (m_selection) {
            if (m_decoded)
                mask = m_selection->output.contains(at) ? 255 : 0;
            else
                for (unsigned i = 0; i < 8; i++)
                    if (m_selection->bits.contains(at * 8 + i))
                        mask |= 1u << (m_selection->order == Order::Lsb ? i : 7 - i);
        }
        for (auto part : m_fragments)
            for (unsigned bit = 0; bit < 8; ++bit)
                if (part.contains(at * 8 + bit))
                    mask |= 1u << bit;
        cells.push_back(QVariantMap{
                { "hex",
                  value < 0 ? QStringLiteral("··")
                            : QString::number(value, 16).rightJustified(2, '0').toUpper() },
                { "ascii", QString(QChar(value >= 32 && value <= 126 ? value : '.')) },
                { "bits",
                  value < 0 ? QStringLiteral("········")
                            : QString::number(value, 2).rightJustified(8, '0') },
                { "mask", mask } });
    }
    return cells;
}
QHash<int, QByteArray> ByteRows::roleNames() const
{
    return { { Qt::DisplayRole, "address" }, { Qt::UserRole, "cells" } };
}
void ByteRows::refresh()
{
    if (rowCount())
        emit dataChanged(index(0), index(rowCount() - 1), { Qt::UserRole });
}
void ByteRows::retryPages()
{
    m_requested.clear();
    refresh();
}
void ByteRows::fragments(std::vector<Range> spans)
{
    m_selection = nullptr;
    m_fragments = std::move(spans);
    refresh();
}
void ByteRows::select(const Node *node)
{
    m_fragments.clear();
    m_selection = node;
    refresh();
}
int ByteRows::reveal(Offset at)
{
    if (at >= m_size)
        return -1;
    if (at < m_base || at - m_base >= window) {
        beginResetModel();
        m_base = at - at % window;
        endResetModel();
    }
    return int((at - m_base) / columns);
}
} // namespace dacoviewer
