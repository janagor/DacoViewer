#ifndef DACOVIEWER_HUFFMANTREE_H
#define DACOVIEWER_HUFFMANTREE_H
#include <QStringList>
#include <array>
#include <vector>

namespace dacoviewer {
// Sparse prefix trie. World coordinates are leaf positions and bit depths.
// Indexes are local to one codebook. Only bit strings cross the UI boundary.
struct HuffmanTree
{
    struct Node
    {
        QString prefix;
        int parent = -1;
        std::array<int, 2> child{ -1, -1 };
        int symbol = -1, count = 0;
        double x = 0;
        bool collapsed = false, hidden = false;
    };
    std::vector<Node> nodes;
    int depth = 0;
    double left = 0, right = 0;

    static HuffmanTree build(const QStringList &words)
    {
        HuffmanTree tree;
        if (words.size() > 288)
            return tree;
        tree.nodes.emplace_back();
        for (int symbol = 0; symbol < words.size(); ++symbol) {
            const auto &word = words[symbol];
            if (word.isEmpty())
                continue;
            if (word.size() > 15)
                return { };
            tree.depth = qMax(tree.depth, int(word.size()));
            int at = 0;
            for (auto digit : word) {
                if ((digit != '0' && digit != '1') || tree.nodes[at].symbol >= 0)
                    return { };
                auto bit = digit == '1';
                int next = tree.nodes[at].child[bit];
                if (next < 0) {
                    next = int(tree.nodes.size());
                    tree.nodes[at].child[bit] = next;
                    tree.nodes.push_back({ tree.nodes[at].prefix + digit, at });
                }
                at = next;
            }
            auto &leaf = tree.nodes[at];
            if (leaf.symbol >= 0 || leaf.child[0] >= 0 || leaf.child[1] >= 0)
                return { };
            leaf.symbol = symbol;
        }
        if (!tree.depth)
            return { };
        tree.reset();
        return tree;
    }

    int index(const QString &prefix) const
    {
        int at = nodes.empty() ? -1 : 0;
        for (auto digit : prefix) {
            if (at < 0 || (digit != '0' && digit != '1'))
                return -1;
            at = nodes[at].child[digit == '1'];
        }
        return at;
    }
    void reset()
    {
        if (nodes.empty())
            return;
        int slot = 0;
        layout(0, slot);
        refresh();
    }
    void move(int at, double delta)
    {
        if (nodes[at].symbol >= 0)
            return;
        const auto &prefix = nodes[at].prefix;
        for (auto &node : nodes)
            if (node.prefix.startsWith(prefix))
                node.x += delta;
        refresh();
    }
    void refresh()
    {
        left = right = nodes.front().x;
        for (auto &node : nodes) {
            node.hidden =
                    node.parent >= 0 && (nodes[node.parent].hidden || nodes[node.parent].collapsed);
            if (!node.hidden) {
                left = qMin(left, node.x);
                right = qMax(right, node.x);
            }
        }
    }

private:
    void layout(int at, int &slot)
    {
        auto &node = nodes[at];
        node.collapsed = false;
        if (node.symbol >= 0) {
            node.x = slot++;
            node.count = 1;
            return;
        }
        node.count = 0;
        node.x = 0;
        int children = 0;
        for (int next : node.child) {
            if (next < 0)
                continue;
            layout(next, slot);
            node.count += nodes[next].count;
            node.x += nodes[next].x;
            ++children;
        }
        node.x /= children;
    }
};
} // namespace dacoviewer
#endif
