#include "huffmangraph.h"
#include <QMouseEvent>
#include <QPainter>
#include <utility>

namespace {
const QColor mint("#76e5c4"), amber("#ffbc66"), ink("#101823"), muted("#91acc9");
QPointF location(const dacoviewer::HuffmanTree::Node &node)
{
    return { node.x, double(node.prefix.size()) };
}
} // namespace

HuffmanGraph::HuffmanGraph()
{
    setAcceptedMouseButtons(Qt::LeftButton | Qt::MiddleButton);
    connect(this, &HuffmanGraph::highlightChanged, this, [this] { update(); });
}

void HuffmanGraph::load(const QStringList &words, int alphabet)
{
    m_tree = dacoviewer::HuffmanTree::build(words);
    m_alphabet = alphabet;
    fit();
}

QRectF HuffmanGraph::plot() const
{
    return { 40, 0, qMax(1., width() - 48), qMax(1., height()) };
}

QRectF HuffmanGraph::mapArea() const
{
    double h = qBound(24., height() * .22, 86.);
    double w = qBound(100., width() * .28, 240.);
    return { width() - w - 6, height() - h - 6, w, h };
}

QTransform HuffmanGraph::transform(bool miniature) const
{
    QTransform t;
    if (miniature) {
        auto box = mapArea().adjusted(5, 5, -5, -5);
        t.translate(box.center().x(), box.center().y());
        t.scale(box.width() / qMax(1., m_tree.right - m_tree.left),
                box.height() / qMax(1, m_tree.depth));
        t.translate(-(m_tree.left + m_tree.right) / 2, -m_tree.depth * .5);
    } else {
        t.translate(plot().center().x(), plot().center().y());
        t.scale(m_scale, m_level);
        t.translate(-m_center.x(), -m_center.y());
    }
    return t;
}

QPointF HuffmanGraph::position(const QString &prefix) const
{
    int at = m_tree.index(prefix);
    if (at < 0 || m_tree.nodes[at].hidden)
        return { -1, -1 };
    return transform().map(location(m_tree.nodes[at]));
}

void HuffmanGraph::changed()
{
    update();
    emit viewportChanged();
}

void HuffmanGraph::geometryChange(const QRectF &now, const QRectF &old)
{
    QQuickPaintedItem::geometryChange(now, old);
    if (m_fitted)
        fit();
    else
        update();
}

void HuffmanGraph::fit()
{
    m_drag = Drag::None;
    m_fitted = true;
    m_center = { (m_tree.left + m_tree.right) / 2, m_tree.depth * .5 };
    m_scale = qMin(pitch, plot().width() / (1 + m_tree.right - m_tree.left));
    // Fit depth independently so a wide alphabet never becomes a flat line.
    m_level = qBound(1., (height() - qMin(48., height() * .25)) / qMax(1, m_tree.depth), 84.);
    changed();
}

void HuffmanGraph::reset()
{
    m_tree.reset();
    fit();
}

bool HuffmanGraph::expand(int index)
{
    if (index < 0 || !m_tree.nodes[index].hidden)
        return false;
    for (int i = m_tree.nodes[index].parent; i >= 0; i = m_tree.nodes[i].parent)
        m_tree.nodes[i].collapsed = false;
    m_tree.refresh();
    return true;
}

void HuffmanGraph::focusPath(const QString &prefix)
{
    int at = m_tree.index(prefix);
    if (at < 0)
        return;
    expand(at);
    double lo = m_tree.nodes[at].x, hi = lo;
    for (int i = at; i >= 0; i = m_tree.nodes[i].parent) {
        lo = qMin(lo, m_tree.nodes[i].x);
        hi = qMax(hi, m_tree.nodes[i].x);
    }
    m_fitted = false;
    // Keep both ends of a right-going path clear of the minimap.
    double available = qMax(1., mapArea().top() - 4);
    m_scale = qBound(.001, (plot().width() - 102) / (hi - lo + 1), 2 * pitch);
    m_level = qBound(1., (available - qMin(52., available * .25)) / qMax(1, int(prefix.size())),
                     100.);
    m_center = { (lo + hi) / 2, prefix.size() * .5 + (height() - available) / 2 / m_level };
    changed();
}

void HuffmanGraph::reveal(const QString &prefix)
{
    int at = m_tree.index(prefix);
    if (at < 0)
        return;
    if (expand(at) && m_fitted)
        fit();
    auto pt = position(prefix);
    if (!plot().adjusted(8, 8, -8, -8).contains(pt) || (!m_fitted && mapArea().contains(pt))) {
        m_fitted = false;
        m_center = location(m_tree.nodes[at]);
    }
    changed();
}

void HuffmanGraph::magnify(double factor, QPointF anchor)
{
    m_fitted = false;
    auto world = transform().inverted().map(anchor);
    auto scale = qBound(qMin(1., plot().width() / (1 + m_tree.right - m_tree.left)),
                        m_scale * factor, pitch * 6);
    // Keep depth readable at low zoom. Scale both axes in the detail view.
    m_level = qBound(4., m_level * (scale + 40) / (m_scale + 40), 480.);
    m_scale = scale;
    m_center += world - transform().inverted().map(anchor);
    changed();
}
void HuffmanGraph::zoomBy(double factor)
{
    magnify(factor, plot().center());
}
void HuffmanGraph::wheelEvent(QWheelEvent *event)
{
    if (event->angleDelta().y())
        magnify(event->angleDelta().y() > 0 ? 1.35 : 1 / 1.35, event->position());
    event->accept();
}

QSizeF HuffmanGraph::labelSize(const Node &node) const
{
    if (node.symbol < 0) {
        if (m_level >= 28 && (m_scale >= 38 || node.count * m_scale >= 54))
            return { node.prefix.isEmpty() && m_scale * node.count >= 100 ? 96. : 36., 22 };
    } else if (m_scale >= 153 && m_level >= 68)
        return { 148, 42 };
    else if (m_scale >= 42 && m_level >= 38)
        return { m_scale >= 98 ? 96. : 36., 22 };
    return { 0, 0 };
}

int HuffmanGraph::hit(QPointF point) const
{
    auto t = transform();
    double best = 1e9;
    int found = -1;
    for (int i = 0; i < int(m_tree.nodes.size()); ++i) {
        const auto &node = m_tree.nodes[i];
        if (node.hidden)
            continue;
        auto d = t.map(location(node)) - point;
        auto size = labelSize(node);
        if (qAbs(d.x()) > qMax(7., size.width() / 2) || qAbs(d.y()) > qMax(6., size.height() / 2))
            continue;
        double distance = d.x() * d.x() + d.y() * d.y();
        if (distance < best) {
            best = distance;
            found = i;
        }
    }
    return found;
}

void HuffmanGraph::navigate(QPointF point)
{
    m_center = transform(true).inverted().map(point);
    m_center.setX(qBound(m_tree.left, m_center.x(), m_tree.right));
    m_center.setY(qBound(0., m_center.y(), double(m_tree.depth)));
    changed();
}

void HuffmanGraph::mousePressEvent(QMouseEvent *event)
{
    forceActiveFocus();
    m_start = event->position();
    if (event->button() == Qt::LeftButton && !m_fitted && mapArea().contains(m_start)) {
        m_drag = Drag::Map;
        navigate(m_start);
        return;
    }
    m_pressed = event->button() == Qt::LeftButton ? hit(m_start) : -1;
    m_drag = Drag::Click;
}
void HuffmanGraph::mouseMoveEvent(QMouseEvent *event)
{
    auto point = event->position();
    auto delta = point - m_start;
    if (m_drag == Drag::Click && delta.manhattanLength() >= 4) {
        m_fitted = false;
        m_drag = m_moving && m_pressed >= 0 && m_tree.nodes[m_pressed].symbol < 0 ? Drag::Move
                                                                                  : Drag::Pan;
    }
    if (m_drag == Drag::Map)
        navigate(point);
    if (m_drag == Drag::Pan || m_drag == Drag::Move) {
        if (m_drag == Drag::Pan)
            m_center -= QPointF(delta.x() / m_scale, delta.y() / m_level);
        else
            m_tree.move(m_pressed, delta.x() / m_scale);
        m_start = point;
        changed();
    }
}
void HuffmanGraph::mouseReleaseEvent(QMouseEvent *)
{
    if (m_drag == Drag::Click && m_pressed >= 0)
        emit inspect(m_tree.nodes[m_pressed].prefix);
    m_drag = Drag::None;
}
void HuffmanGraph::mouseUngrabEvent()
{
    m_drag = Drag::None;
}
void HuffmanGraph::mouseDoubleClickEvent(QMouseEvent *event)
{
    m_drag = Drag::None;
    if (event->button() != Qt::LeftButton || (!m_fitted && mapArea().contains(event->position())))
        return;
    int at = hit(event->position());
    if (at < 0)
        return;
    auto &node = m_tree.nodes[at];
    emit inspect(node.prefix);
    if (node.symbol >= 0) {
        m_fitted = false;
        m_scale = qMax(m_scale, pitch * 1.6);
        m_level = qMax(m_level, 86.);
        m_center = location(node);
    } else {
        node.collapsed = !node.collapsed;
        m_tree.refresh();
        if (m_fitted && !node.collapsed) {
            fit();
            return;
        }
    }
    changed();
}

QString HuffmanGraph::label(const Node &node) const
{
    if (node.symbol < 0)
        return QString("%1 symbols").arg(node.count);
    if (m_alphabet == 1 && node.symbol == 256)
        return "End of block";
    if ((m_alphabet == 1 && node.symbol > 285) || (m_alphabet == 2 && node.symbol > 29))
        return QString("Reserved %1").arg(node.symbol);
    QString kind = m_alphabet == 0 ? "Code length"
            : m_alphabet == 2      ? "Distance"
            : node.symbol < 256    ? "Literal"
                                   : "Length";
    return kind + " " + QString::number(node.symbol);
}
QString HuffmanGraph::describe(const QString &prefix) const
{
    int at = m_tree.index(prefix);
    return at < 0 ? QString() : label(m_tree.nodes[at]);
}

void HuffmanGraph::drawTree(QPainter &p, bool miniature) const
{
    const auto t = transform(miniature);
    const auto &nodes = m_tree.nodes;
    auto drawEdge = [&](const Node &node, QColor color, double weight) {
        p.setPen(QPen(color, miniature ? weight * .5 : weight, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(t.map(location(nodes[node.parent])), t.map(location(node)));
    };
    for (const auto &node : nodes)
        if (!node.hidden && node.parent >= 0)
            drawEdge(node, QColor("#48617c"), 1.15);

    // Repaint highlighted paths above all background edges, even after manual moves.
    const bool browsing = m_inspected != "-";
    const auto active = browsing ? m_inspected : m_selected;
    const auto reached = active.left(m_progress);
    auto path = [&](const QString &prefix, QColor color, double weight) {
        for (int i = m_tree.index(prefix); i > 0; i = nodes[i].parent)
            if (!nodes[i].hidden)
                drawEdge(nodes[i], color, weight);
    };
    if (!m_selected.isEmpty())
        path(m_selected, mint, browsing ? 5 : 2);
    if (browsing || !active.isEmpty()) {
        path(active, browsing ? QColor("#ab7841") : QColor("#449989"), 2);
        path(reached, browsing ? amber : mint, 3.5);
    }
    if (miniature)
        return;

    QFont font = p.font();
    font.setPixelSize(12);
    font.setBold(true);
    p.setFont(font);
    // Keep labels in screen pixels. Cull offscreen detail and suppress
    // collisions if the user has dragged two branches together.
    std::array<QList<QRectF>, 16> labels;
    auto space = [&](int level, QRectF rect) {
        for (const auto &other : std::as_const(labels[level]))
            if (rect.intersects(other))
                return false;
        labels[level].append(rect.adjusted(-2, -1, 2, 1));
        return true;
    };
    for (const auto &node : nodes) {
        if (node.hidden)
            continue;
        auto at = t.map(location(node));
        if (!boundingRect().adjusted(-90, -30, 90, 30).contains(at))
            continue;
        int depth = int(node.prefix.size());
        const bool current = (browsing || !active.isEmpty()) && reached == node.prefix;
        const bool selected = !m_selected.isEmpty() && m_selected.startsWith(node.prefix);
        const bool inspect = browsing && active.startsWith(node.prefix);
        const bool leaf = node.symbol >= 0;
        const auto color = inspect ? amber : selected ? mint : leaf ? QColor("#9dbbdd") : muted;
        const auto size = labelSize(node);
        const bool full = size.height() > 22;
        if (m_scale >= 42 && m_level >= 54 && depth) {
            QPointF mid = (at + t.map(location(nodes[node.parent]))) * .5;
            QRectF badge(mid.x() - 8, mid.y() - 8, 16, 16);
            p.setPen(Qt::NoPen);
            p.setBrush(ink);
            p.drawRoundedRect(badge, 4, 4);
            p.setPen(color);
            p.drawText(badge, Qt::AlignCenter, node.prefix.right(1));
        }
        QRectF box(at - QPointF(size.width() / 2, size.height() / 2), size);
        p.setPen(QPen(color, current ? 2.5 : 1));
        p.setBrush(current ? color : QColor(node.collapsed ? "#41362c" : "#1d3148"));
        if (!size.isEmpty() && space(depth, box)) {
            QString text;
            if (leaf)
                text = size.width() >= 96                       ? label(node)
                        : m_alphabet == 1 && node.symbol == 256 ? "EOB"
                                                                : QString::number(node.symbol);
            else {
                text = (node.collapsed ? "+" : "") + QString::number(node.count);
                if (size.width() >= 96)
                    text = "Root · " + text;
            }
            p.drawRoundedRect(box, leaf ? 4 : 11, leaf ? 4 : 11);
            p.setPen(current ? ink : color);
            p.drawText(box.adjusted(0, 0, 0, full ? -18 : 0), Qt::AlignCenter, text);
            if (full) {
                font.setBold(false);
                font.setPixelSize(11);
                p.setFont(font);
                p.drawText(box.adjusted(0, 19, 0, 0), Qt::AlignCenter,
                           node.prefix + " · " + QString::number(depth)
                                   + (depth == 1 ? " bit" : " bits"));
                font.setBold(true);
                font.setPixelSize(12);
                p.setFont(font);
            }
        } else {
            auto r = qBound(1., m_scale * .32, leaf ? 5. : 3.5);
            if (node.collapsed) {
                p.setPen(amber);
                p.drawRect(QRectF(at.x() - 5, at.y() - 5, 10, 10));
                p.drawText(QRectF(at.x() - 6, at.y() - 8, 12, 16), Qt::AlignCenter, "+");
            } else {
                if (leaf)
                    p.setBrush(color);
                p.drawEllipse(at, r, r);
            }
        }
    }
    if (browsing || !active.isEmpty()) {
        auto cursor = position(reached);
        if (cursor != QPointF(-1, -1)) {
            p.setPen(QPen(browsing ? amber : mint, 2));
            p.setBrush(Qt::NoBrush);
            if (labelSize(nodes[m_tree.index(reached)]).isEmpty())
                p.drawEllipse(cursor, 6, 6);
        }
    }
}

void HuffmanGraph::paint(QPainter *painter)
{
    if (m_tree.nodes.empty())
        return;
    auto &p = *painter;
    p.setRenderHint(QPainter::Antialiasing);
    QFont font = p.font();
    font.setPixelSize(11);
    p.setFont(font);
    auto t = transform();
    for (int i = 0; i <= m_tree.depth; ++i) {
        double y = t.map(QPointF(0, i)).y();
        p.setPen(QColor("#24354a"));
        p.drawLine(QPointF(38, y), QPointF(width(), y));
        if (i % qCeil(15 / m_level) == 0) {
            p.setPen(muted);
            p.drawText(QRectF(0, y - 8, 36, 16), Qt::AlignCenter,
                       i ? QString::number(i) + (i == 1 ? " bit" : " bits") : "Root");
        }
    }
    p.save();
    p.setClipRect(QRectF(37, 0, width() - 37, height()));
    drawTree(p, false);
    p.restore();
    if (!m_fitted) {
        auto box = mapArea();
        p.setBrush(ink);
        p.setPen(QColor("#45617d"));
        p.drawRoundedRect(box, 4, 4);
        p.setClipRect(box);
        drawTree(p, true);
        auto viewport = transform(true).mapRect(t.inverted().mapRect(plot()));
        p.setPen(QPen(mint, 1.5));
        p.setBrush(QColor(118, 229, 196, 40));
        p.drawRect(viewport.intersected(box.adjusted(1, 1, -1, -1)));
    }
}
