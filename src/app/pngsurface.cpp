#include "pngsurface.h"
#include <dacoviewer/png.h>
#include <QPainter>
#include <cmath>

void PngSurface::paint(QPainter *painter)
{
    auto o = m_view.value("point").toMap();
    auto n = [&](const char *key) { return o.value(key).toInt(); };
    auto data = o.value("tile").toByteArray();
    int w = n("tw"), h = n("th"), step = n("step");
    using Tile = dacoviewer::PngTile;
    constexpr int stride = Tile::stride;
    if (w <= 0 || h <= 0 || step <= 0 || data.size() != w * h * stride)
        return;
    double zoom = m_view.value("zoom").toDouble();
    auto pos = [&](double x, double y) {
        return QPointF(m_view.value("ox").toDouble() + x * zoom,
                       m_view.value("oy").toDouble() + y * zoom);
    };
    painter->setClipRect(
            QRectF(pos(0, 0), pos(m_view.value("width").toInt(), m_view.value("height").toInt())));
    bool heat = m_view.value("heat").toBool(), raw = m_view.value("raw").toBool();
    bool overlay = m_view.value("overlay").toBool();
    bool linked = m_view.value("linked").toBool() && n("pinned");
    auto coverage = heat ? Tile::residualCovered : Tile::pixelCovered;
    int channel = std::clamp(n("channel"), 0, 3);
    bool combined = n("combined");
    bool rgb = m_view.value("rgb").toBool();
    auto combinedLevel = [raw](int v) { return raw ? v : (v + 128) % 256; };
    auto texel = [&](int i, int j) {
        return reinterpret_cast<const uchar *>(data.constData()) + (j * w + i) * stride;
    };
    QImage raster(w, h, QImage::Format_ARGB32);
    constexpr QRgb colors[] = { 0xff965ba8, 0xff658fde, 0xffe1ad4b, 0xff63c2b9,
                                0xffc86747, 0xff5d9361, 0xff936686 };
    for (int j = 0; j < h; ++j) {
        auto *row = reinterpret_cast<QRgb *>(raster.scanLine(j));
        for (int i = 0; i < w; ++i) {
            auto *v = texel(i, j);
            QRgb color = qRgba(v[0], v[1], v[2], v[3]);
            if (heat && combined) {
                auto *res = v + Tile::residual;
                color = qRgb(combinedLevel(res[0]), combinedLevel(res[rgb ? 1 : 0]),
                             combinedLevel(res[rgb ? 2 : 0]));
            } else if (heat) {
                int value = v[Tile::residual + channel];
                int level = std::min(255, 60 + int(18 * std::sqrt(std::min(value, 256 - value))));
                color = raw            ? qRgb(value, value, value)
                        : value == 0   ? qRgb(42, 52, 61)
                        : value >= 128 ? qRgb(36, level * 3 / 4, level)
                                       : qRgb(level, level * 2 / 3, 38);
            } else if (overlay && v[Tile::pass] >= 1 && v[Tile::pass] <= 7)
                color = colors[v[Tile::pass] - 1];
            if (linked && (v[Tile::coverage] & coverage))
                color = 0xff35cba4;
            row[i] = color;
        }
    }
    if (!heat) {
        for (int i = 0; i < width(); i += 12)
            for (int j = 0; j < height(); j += 12)
                painter->fillRect(i, j, 12, 12,
                                  ((i + j) / 12) % 2 ? QColor("#344358") : QColor("#1c2936"));
    }
    painter->setRenderHint(QPainter::SmoothPixmapTransform, false);
    painter->drawImage(QRectF(pos(n("tx"), n("ty")), QSizeF(w * step * zoom, h * step * zoom)),
                       raster);
    if (step == 1 && zoom >= 14) {
        QFont font = painter->font();
        font.setPixelSize(11);
        painter->setFont(font);
        for (int j = 0; j < h; ++j)
            for (int i = 0; i < w; ++i) {
                int x = n("tx") + i, y = n("ty") + j;
                QRectF cell(pos(x, y), QSizeF(zoom, zoom));
                painter->setPen(QColor(119, 132, 142, 155));
                painter->drawRect(cell);
                if (zoom >= 46) {
                    auto *v = texel(i, j);
                    auto number = [raw, v](int c) {
                        auto b = v[Tile::residual + c];
                        return QString::number(raw || b < 128 ? b : b - 256);
                    };
                    QString text;
                    if (!heat)
                        text = QColor(v[0], v[1], v[2]).name();
                    else if (combined && rgb)
                        text = number(0) + "\n" + number(1) + "\n" + number(2);
                    else
                        text = number(channel);
                    if (zoom >= 72)
                        text = QString("%1,%2\n").arg(x).arg(y) + text;
                    if (overlay && !heat)
                        text += "\nP" + QString::number(v[Tile::pass]);
                    painter->setPen(Qt::black);
                    painter->drawText(cell.translated(1, 1), Qt::AlignCenter, text);
                    painter->setPen(Qt::white);
                    painter->drawText(cell, Qt::AlignCenter, text);
                }
            }
    }
    if (!n("pinned") || n("blockOnly"))
        return;
    int x = n("x"), y = n("y");
    auto center = pos(x + .5, y + .5);
    if (n("markerOnly")) {
        // A marker resolves to the first sample in its pass row. Limit
        // work to visible samples, including very wide zoomed-out images.
        int dx = std::max(1, n("dx"));
        int first = x + (std::max(0, n("tx") - x) + dx - 1) / dx * dx;
        int end = std::min(n("tx") + w * step, m_view.value("width").toInt());
        auto thickness = std::clamp(zoom, 1., 3.);
        auto mark = [&](int start, int count) {
            painter->fillRect(QRectF(pos(start, y).x(), center.y() - thickness / 2,
                                     std::max(1., count * zoom), thickness),
                              QColor("#ffbc66"));
        };
        if (dx == 1)
            mark(first, end - first);
        else
            for (int i = first; i < end; i += dx * std::max(1, step / dx))
                mark(i, 1);
        return;
    }
    painter->setPen(QPen(QColor(255, 255, 255, 145), 1));
    painter->drawLine(QPointF(0, center.y()), QPointF(width(), center.y()));
    painter->drawLine(QPointF(center.x(), 0), QPointF(center.x(), height()));
    auto box = [&](int a, int b, bool dashed, int gw = 1, int gh = 1) {
        if (a < 0 || b < 0)
            return;
        QRectF cell(pos(a, b), QSizeF(zoom * gw, zoom * gh));
        if (zoom < 5)
            cell.adjust(-3, -3, 3, 3);
        painter->setPen(QPen(Qt::black, 4));
        painter->drawRect(cell);
        painter->setPen(QPen(dashed ? QColor("#ffbc66") : QColor("#76ffe2"), 2,
                             dashed ? Qt::DashLine : Qt::SolidLine));
        painter->drawRect(cell);
    };
    if (o.contains("op")) {
        int columns = m_view.value("width").toInt();
        int source = n("source");
        if (source >= 0)
            box(source % columns, source / columns, true);
        if (o.value("op") == "RUN") {
            // Cover the complete interval even when it wraps to another row.
            for (int i = 0; i < n("length"); ++i) {
                int at = n("begin") + i;
                QRectF cell(pos(at % columns, at / columns), QSizeF(zoom, zoom));
                painter->fillRect(cell, QColor(53, 203, 164, 90));
                painter->setPen(QPen(QColor("#76e5c4"), 1));
                painter->drawRect(cell);
            }
        }
    }
    int mode = m_view.value("predictors").toBool() ? n("filter") : 0,
        dx = n("dx") * std::max(1, 8 / m_view.value("depth", 8).toInt());
    int left = x - dx, above = y - n("dy");
    if (mode == 1 || mode >= 3)
        box(left, y, true);
    if (mode >= 2)
        box(x, above, true);
    if (mode == 4)
        box(left, above, true);
    if (linked && n("distance") && !n("copyMarker") && (n("copyX") != x || n("copyY") != y)) {
        QLineF link(pos(n("copyX") + .5, n("copyY") + .5), center);
        painter->setPen(QPen(QColor("#ff88bd"), 3));
        painter->drawLine(link);
        painter->save();
        painter->translate(center);
        painter->rotate(-link.angle());
        painter->drawLine(-10, -5, 0, 0);
        painter->drawLine(-10, 5, 0, 0);
        painter->restore();
    }
    box(x, y, false, n("gw"), n("gh"));
}
