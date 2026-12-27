#include "controller.h"

namespace dacoviewer {
namespace {
const QStringList ops{ "INDEX", "DIFF", "LUMA", "RUN", "RGB", "RGBA" };
const QStringList components{ "R", "G", "B", "A" };

QString hex(unsigned value, int width = 2)
{
    return QString::number(value, 16).toUpper().rightJustified(width, '0');
}
QString values(unsigned rgba)
{
    return QString("%1, %2, %3, %4")
            .arg(rgba >> 24)
            .arg((rgba >> 16) & 255)
            .arg((rgba >> 8) & 255)
            .arg(rgba & 255);
}
QString swatch(unsigned rgba)
{
    return "#" + hex(rgba & 255) + hex(rgba >> 8, 6);
}
QString bytes(const QoiPacket &p)
{
    QStringList list;
    for (unsigned i = 0; i < p.file.length(); ++i)
        list << hex(p.bytes[i]);
    return list.join(" ");
}
QString space(const QoiSummary &s)
{
    return s.colorspace ? "1 · Linear" : "0 · sRGB + linear alpha";
}
QString distribution(const QoiSummary &s)
{
    QStringList counts;
    for (int i = 0; i < ops.size(); ++i)
        counts << QString("%1 %2").arg(ops[i]).arg(s.counts[size_t(i)]);
    return counts.join(" · ");
}
QVariantList fields(const QoiPacket &p)
{
    QVariantList ribbon;
    auto byte = [&](unsigned i, const QStringList &names, std::initializer_list<int> widths) {
        auto binary = QString::number(p.bytes[i], 2).rightJustified(8, '0');
        int first = 0;
        QVariantList parts;
        for (auto width : widths) {
            auto bits = binary.mid(first, width);
            parts.append(QVariantMap{ { "name", names.value(parts.size()) },
                                      { "bits", bits },
                                      { "value", bits.toInt(nullptr, 2) },
                                      { "bit", 7 - first } });
            first += width;
        }
        ribbon.append(QVariantMap{ { "offset", QString::number(p.file.begin + i) },
                                   { "hex", hex(p.bytes[i]) },
                                   { "fields", parts } });
    };
    switch (p.op) {
    case QoiOp::Index:
        byte(0, { "Tag", "Slot" }, { 2, 6 });
        break;
    case QoiOp::Diff:
        byte(0, { "Tag", "ΔR+2", "ΔG+2", "ΔB+2" }, { 2, 2, 2, 2 });
        break;
    case QoiOp::Luma:
        byte(0, { "Tag", "ΔG+32" }, { 2, 6 });
        byte(1, { "ΔR−ΔG+8", "ΔB−ΔG+8" }, { 4, 4 });
        break;
    case QoiOp::Run:
        byte(0, { "Tag", "Count−1" }, { 2, 6 });
        break;
    case QoiOp::RGB:
    case QoiOp::RGBA:
        byte(0, { "Literal tag" }, { 8 });
        for (unsigned i = 1; i < p.file.length(); ++i)
            byte(i, { components[int(i) - 1] }, { 8 });
        break;
    }
    return ribbon;
}
QString signedNumber(int value)
{
    return (value > 0 ? "+" : "") + QString::number(value);
}
} // namespace

QString Controller::qoiStats() const
{
    return QString("%1 B · %2").arg(m_snapshot->size).arg(distribution(*m_snapshot->qoi));
}
QVariantMap Controller::imageInfo() const
{
    if (!m_snapshot || !m_snapshot->qoi)
        return png();
    auto &s = *m_snapshot->qoi;
    auto bytes = m_snapshot->size;
    auto raster = m_snapshot->delivered;
    QString stats = QString("Raster %1 B · packets %2 B · header 14 B · marker 8 B · file %3 B · "
                            "raster/file %4×")
                            .arg(raster)
                            .arg(bytes - 22)
                            .arg(bytes)
                            .arg(double(raster) / double(bytes), 0, 'f', 3);
    auto comparison = "Original · " + m_originalStats;
    if (m_filter >= 0)
        comparison += QString("\nVerified · %1 · %2 ms encoding")
                              .arg(qoiStats())
                              .arg(m_snapshot->encodingMs, 0, 'f', 3);
    return {
        { "qoi", true },
        { "width", m_snapshot->width },
        { "height", m_snapshot->height },
        { "channels", components.mid(0, s.channels) },
        { "depth", 8 },
        { "space", space(s) },
        { "filter", m_filter },
        { "pendingFilter", m_pendingFilter.value_or(-2) },
        { "failure", m_pngFailure },
        { "stats", stats },
        { "comparison", comparison },
        { "distribution", distribution(s) },
        { "tokens", double(s.packets) },
        { "marker", QString::number(bytes - 8) },
        { "coverage",
          QString("%1 packets · %2 RUN pixels · %3 INDEX reads · structurally valid · no checksum")
                  .arg(s.packets)
                  .arg(s.runPixels)
                  .arg(s.counts[0]) }
    };
}
QVariantMap Controller::qoiDetails(const PngReply &r) const
{
    auto &s = *r.qoi;
    auto &p = s.packet;
    auto width = m_snapshot->width;
    auto &info = *m_snapshot->qoi;
    auto coord = [width](Offset n) { return QString("(%1, %2)").arg(n % width).arg(n / width); };
    auto opcode = ops[int(p.op)];
    auto file = QString::number(p.file.begin);
    if (p.file.length() > 1)
        file += "–" + QString::number(p.file.end - 1);
    QString operation = QString("%1 · %2 · byte %3").arg(opcode, bytes(p), file);
    if (p.op == QoiOp::Run)
        operation += QString(" · output %1 of %2")
                             .arg(r.sequence - p.pixels.begin + 1)
                             .arg(p.pixels.length());
    QString geometry = QString("%1 · pixel %2 · %3 channels · colorspace %4 · raster @ %5")
                               .arg(coord(r.sequence))
                               .arg(r.sequence)
                               .arg(info.channels)
                               .arg(space(info))
                               .arg(r.raster);
    auto read = p.op == QoiOp::Index ? int(p.bytes[0]) : -1;
    auto &victim = s.before[s.write];
    bool collision = victim.origin != UINT64_MAX && victim.rgba != s.current;
    auto entry = [&](QoiSlot cell) {
        return QVariantMap{ { "color", swatch(cell.rgba) },
                            { "rgba", values(cell.rgba) },
                            { "source",
                              cell.origin == UINT64_MAX ? "Initialized" : coord(cell.origin) },
                            { "origin", cell.origin == UINT64_MAX ? -1 : int(cell.origin) } };
    };
    QVariantList before, neighbors;
    for (auto cell : s.before)
        before.append(entry(cell));
    for (auto &item : s.neighbors)
        neighbors.append(QVariantMap{ { "number", int(item.number) },
                                      { "op", ops[int(item.op)] },
                                      { "file", QString::number(item.file.begin) },
                                      { "hex", bytes(item) } });
    auto color = s.current;
    auto hash = QString("(%1 + %2 + %3 + %4) mod 64 = %5")
                        .arg(3 * (color >> 24))
                        .arg(5 * ((color >> 16) & 255))
                        .arg(7 * ((color >> 8) & 255))
                        .arg(11 * (color & 255))
                        .arg(s.write);
    Offset source = p.pixels.begin - 1;
    QString calculation, decision;
    auto &d = s.delta;
    auto &b = p.bytes;
    switch (p.op) {
    case QoiOp::Index:
        source = s.before[b[0]].origin;
        calculation = QString("Read slot %1 before updating slot %2 · %3")
                              .arg(read)
                              .arg(s.write)
                              .arg(source == UINT64_MAX ? "initialized transparent black"
                                                        : coord(source));
        decision = "Cache hit · " + calculation;
        break;
    case QoiOp::Run:
        calculation = QString("%1 + 1 = %2 copies · %3 through %4")
                              .arg(b[0] & 63)
                              .arg(p.pixels.length())
                              .arg(coord(p.pixels.begin), coord(p.pixels.end - 1));
        decision = "Same RGBA as previous · repeat up to 62 pixels";
        break;
    case QoiOp::Diff:
    case QoiOp::Luma:
        if (p.op == QoiOp::Diff) {
            calculation = QString("(%1, %2, %3) − 2 → ΔRGB (%4, %5, %6)")
                                  .arg((b[0] >> 4) & 3)
                                  .arg((b[0] >> 2) & 3)
                                  .arg(b[0] & 3)
                                  .arg(signedNumber(d[0]), signedNumber(d[1]), signedNumber(d[2]));
            decision = "Same alpha · all RGB deltas fit −2…+1";
        } else {
            calculation =
                    QString("ΔG = %1 − 32 = %2\nΔR = ΔG + (%3 − 8) = %4 · ΔB = ΔG + (%5 − 8) = %6")
                            .arg(b[0] & 63)
                            .arg(signedNumber(d[1]))
                            .arg(b[1] >> 4)
                            .arg(signedNumber(d[0]))
                            .arg(b[1] & 15)
                            .arg(signedNumber(d[2]));
            decision = "Same alpha · ΔG fits −32…+31 and both relative deltas fit −8…+7";
        }
        for (unsigned c = 0; c < 3; ++c) {
            auto shift = 24 - 8 * c;
            calculation += QString("\n%1   (%2 + %3) mod 256 = %4")
                                   .arg(components[int(c)])
                                   .arg((s.previous >> shift) & 255)
                                   .arg(d[c])
                                   .arg((s.current >> shift) & 255);
        }
        calculation += "\nA   unchanged";
        break;
    case QoiOp::RGB:
        calculation = QString("Replace R, G, B · inherit alpha %1").arg(s.previous & 255);
        decision = "No cache hit · RGB deltas exceed DIFF and LUMA ranges";
        break;
    case QoiOp::RGBA:
        source = UINT64_MAX;
        calculation = "Replace R, G, B and A with literal bytes";
        decision = "No cache hit · alpha changed, so the literal includes A";
        break;
    }
    QString dependency = source != UINT64_MAX ? "Source " + coord(source)
            : read >= 0                       ? "Initialized cache"
            : p.op == QoiOp::RGBA             ? "Independent literal"
                                              : "Initial opaque black";
    auto channel = m_query.combined
            ? QString("RGB%1").arg(info.channels == 4 ? "A" : "")
            : components[int(r.pixel.channel)] + " " + QString::number(r.sample);
    return { { "x", r.pixel.x },
             { "y", r.pixel.y },
             { "channel", r.pixel.channel },
             { "byte", 0 },
             { "combined", m_query.combined },
             { "sample", r.sample },
             { "pixel", coord(r.sequence) + " · " + channel },
             { "geometry", geometry },
             { "sequence", int(r.sequence) },
             { "token", int(p.number) },
             { "op", opcode },
             { "operation", operation },
             { "begin", int(p.pixels.begin) },
             { "length", int(p.pixels.length()) },
             { "neighbors", neighbors },
             { "ribbon", fields(p) },
             { "before", before },
             { "written", entry(s.written()) },
             { "read", read },
             { "write", s.write },
             { "collision", collision },
             { "hash", hash },
             { "previous", values(s.previous) },
             { "priorColor", swatch(s.previous) },
             { "calculation", calculation },
             { "decision", decision },
             { "source", source == UINT64_MAX ? -1 : int(source) },
             { "dependency", dependency },
             { "replayFrom", int(s.replayFrom) } };
}
void Controller::qoiStructure(Offset at)
{
    remember();
    unpin();
    bool header = at < 14;
    auto begin = header ? 0 : m_snapshot->size - 8;
    auto end = header ? 14 : m_snapshot->size;
    m_pngScope = (header ? QString("QOI header · %1 × %2 · %3 channels · colorspace %4")
                                   .arg(m_snapshot->width)
                                   .arg(m_snapshot->height)
                                   .arg(m_snapshot->qoi->channels)
                                   .arg(space(*m_snapshot->qoi))
                         : QString("End marker · 00 00 00 00 00 00 00 01"))
            + " · no pixel link";
    m_input.fragments({ { begin * 8, end * 8 } });
    emit selected();
}
QVariantMap Controller::qoiLink(QString offset, int bit)
{
    if (!m_snapshot || !m_snapshot->qoi || m_busy || m_selectionPending || unsigned(bit) > 7)
        return { };
    bool ok = false;
    auto at = offset.toULongLong(&ok);
    if (!ok || at >= m_snapshot->size)
        return { };
    if (at < 14 || at >= m_snapshot->size - 8)
        qoiStructure(at);
    else if (!m_reply.qoi || !m_pinned || !m_reply.qoi->packet.file.contains(at))
        return { };
    return { { "row", m_input.reveal(at) }, { "column", int(at % 8) }, { "bit", bit } };
}
} // namespace dacoviewer
