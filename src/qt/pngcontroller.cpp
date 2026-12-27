#include "controller.h"
#include <algorithm>
#include <utility>
namespace dacoviewer {
namespace {
const QStringList filters{ "None", "Sub", "Up", "Average", "Paeth" };
const QStringList types{ "Stored", "Fixed", "Dynamic" };
QStringList channels(const PngSummary &s)
{
    if (s.indexed)
        return { "Index" };
    if (s.channels == 1)
        return { "Gray" };
    if (s.channels == 2)
        return { "Gray", "A" };
    if (s.channels == 3)
        return { "R", "G", "B" };
    return { "R", "G", "B", "A" };
}
QString hex(unsigned v, int length = 2)
{
    return QString::number(v, 16).rightJustified(length, '0').toUpper();
}
QString span(Range r)
{
    return QString("[%1, %2)").arg(r.begin).arg(r.end);
}
QString op(const Instruction &t)
{
    return t.distance ? "Match" : t.code.length() ? "Literal" : "Stored";
}
QString code(const std::vector<uint8_t> &widths, unsigned index)
{
    if (index >= widths.size() || !widths[index])
        return { };
    auto width = widths[index];
    unsigned value = 0;
    for (unsigned i = 0; i < widths.size(); ++i)
        if (widths[i] && (widths[i] < width || (widths[i] == width && i < index)))
            value += 1u << (width - widths[i]);
    return QString::number(value, 2).rightJustified(width, '0');
}
// Slice the selected instruction at both field and physical IDAT boundaries.
// The model carries decimal file locations so QML never rounds a bit address.
QVariantList bitGroups(const PngReply &r)
{
    QVariantList groups;
    auto append = [&](const QString &name, Offset start, const std::string &text,
                      const std::vector<Range> &fragments, Range field, bool selected) {
        Offset at = start;
        for (auto part : fragments) {
            Offset begin = std::max(field.begin, at);
            Offset end = std::min(field.end, at + part.length());
            if (begin < end && end - start <= text.size()) {
                auto wire = part.begin + begin - at;
                QStringList locations;
                for (auto bit = begin; bit < end; ++bit) {
                    auto fileBit = wire + (bit - begin);
                    locations.append(QString("IDAT bit %1   ·   file %2.%3   ·   %4")
                                             .arg(bit)
                                             .arg(fileBit / 8)
                                             .arg(fileBit % 8)
                                             .arg(name));
                }
                groups.append(QVariantMap{
                        { "locations", locations },
                        { "name", name },
                        { "selected", selected },
                        { "firstBit", int(begin - start) },
                        { "bitCount", int(text.size()) },
                        { "bits", QString::fromStdString(text.substr(begin - start, end - begin)) },
                        { "logical", QString::number(begin) },
                        { "file", QString::number(wire / 8) },
                        { "bit", int(wire % 8) } });
            }
            at += part.length();
        }
    };
    auto structure = [&](const QString &name, const BitField &f) {
        append(name, f.begin, f.bits, f.fragments, { f.begin, f.begin + f.bits.size() }, false);
    };
    structure("Header", r.header);
    auto &t = r.token;
    if (t.number) {
        auto start = t.bits.begin;
        if (!t.code.length())
            start += 8 * (r.filtered - t.output.begin);
        auto add = [&](const QString &name, Range field) {
            append(name, start, r.ribbon, r.fragments, field, true);
        };
        if (!t.code.length())
            add("Payload", { start, start + 8 });
        else if (!t.distance)
            add("Literal", t.code);
        else {
            add("Length", t.code);
            add("Length extra", { t.code.end, t.distanceCode.begin });
            add("Distance", t.distanceCode);
            add("Distance extra", { t.distanceCode.end, t.bits.end });
        }
    }
    structure("End of block", r.eob);
    structure("Padding", r.paddingBits);
    return groups;
}
void neighborhood(QVariantMap &m, const QStringList &c, unsigned width, unsigned height,
                  const PngReply &r)
{
    auto v = r.pixel;
    QVariantList grid, values;
    for (int i = 0; i < 25; ++i) {
        int x = int(v.x) + i % 5 - 2, y = int(v.y) + i / 5 - 2;
        auto cell = r.neighborhood[size_t(i)];
        QStringList samplesText;
        for (unsigned j = 0; j < unsigned(c.size()); ++j)
            samplesText << c.value(int(j)) + " " + QString::number(cell.channels[j]);
        grid.append(
                QVariantMap{ { "stored", samplesText.join("\n") },
                             { "x", x },
                             { "y", y },
                             { "valid", unsigned(x) < width && unsigned(y) < height },
                             { "value", cell.sample },
                             { "color", "#" + hex(cell.rgba & 255) + hex(cell.rgba >> 8, 6) } });
    }
    QStringList stored;
    for (unsigned i = 0; i < unsigned(c.size()); ++i) {
        values.append(r.channels[i]);
        stored << c.value(int(i)) + " " + QString::number(r.channels[i]);
    }
    m["stored"] = stored.join("   ");
    m["grid"] = grid;
    m["values"] = values;
}
QVariantMap pointDetails(const PngSummary &s, unsigned width, unsigned height, const PngReply &r,
                         bool combined, bool encoding)
{
    auto c = channels(s);
    auto label = [&](unsigned channel, unsigned byte) {
        return c.value(int(channel)) + (s.depth == 16 ? (byte ? " lo" : " hi") : "");
    };
    auto &t = r.token;
    QVariantList blocks;
    for (auto &b : r.blocks)
        blocks.append(QVariantMap{ { "n", double(b.number) },
                                   { "label",
                                     QString("%1 %2 %3")
                                             .arg(b.number)
                                             .arg(types.value(int(b.type)))
                                             .arg(span(b.bits)) } });
    QVariantMap m{ { "blocks", blocks }, { "bitGroups", bitGroups(r) }, { "combined", combined } };
    QVariantList alphabets;
    const QStringList names{ "Code lengths", "Literal / length", "Distance" };
    for (auto i : { 1u, 2u, 0u }) {
        if (std::ranges::any_of(r.widths[i], [](auto value) { return value != 0; }))
            alphabets.append(QVariantMap{ { "number", i }, { "label", names[int(i)] } });
    }
    m["alphabets"] = alphabets;
    auto b = std::ranges::find(r.blocks, t.block, &Block::number);
    if (b != r.blocks.end()) {
        m["blockType"] = types.value(int(b->type));
        m["blockRange"] = span(b->bits);
        if (!b->type)
            m["payload"] = span({ b->bits.end - 8 * b->output.length(), b->bits.end });
    }
    if (r.blockOnly()) {
        auto description = QString("Block %1 · %2 · IDAT bits %3 · output %4 · empty")
                                   .arg(t.block)
                                   .arg(types.value(int(b->type)))
                                   .arg(span(b->bits))
                                   .arg(span(b->output));
        m.insert(QVariantMap{ { "blockOnly", true },
                              { "block", double(t.block) },
                              { "operation", description },
                              { "path", description },
                              { "logical", description },
                              { "construction", QString::fromStdString(r.construction) },
                              { "channel", r.pixel.channel },
                              { "byte", r.pixel.byte } });
        return m;
    }
    auto v = r.pixel;
    m.insert(QVariantMap{ { "x", v.x },
                          { "y", v.y },
                          { "channel", v.channel },
                          { "byte", v.byte },
                          { "pass", r.pass },
                          { "line", r.line },
                          { "dx", r.dx },
                          { "dy", r.dy },
                          { "row", double(r.row) },
                          { "marker", double(r.marker) },
                          { "at", double(r.filtered) },
                          { "filter", r.filter },
                          { "filterName", filters.value(int(r.filter)) },
                          { "markerOnly", bool(r.isMarker) },
                          { "token", double(t.number) },
                          { "block", double(t.block) },
                          { "length", double(t.output.length()) },
                          { "distance", t.distance },
                          { "begin", double(t.output.begin) },
                          { "history", int(r.history.size()) },
                          { "copyMarker", bool(r.copiedMarker) },
                          { "construction", QString::fromStdString(r.construction) },
                          { "error", QString::fromStdString(r.error) } });
    if (t.distance && !r.copiedMarker) {
        m["copyX"] = r.copied.x;
        m["copyY"] = r.copied.y;
    }
    unsigned samples = 1;
    if (r.isMarker) {
        auto row = s.adam ? QString("Adam7 pass %1 · pass row %2").arg(r.pass).arg(r.line)
                          : QString("Scanline %1").arg(r.row);
        m["rowDescription"] = QString(encoding ? "%1 · %2 filter (%3) · marker byte %4"
                                               : "%1 · %2 filter (%3) · inflated byte %4")
                                      .arg(row, filters.value(int(r.filter)))
                                      .arg(r.filter)
                                      .arg(r.marker);
    } else {
        neighborhood(m, c, width, height, r);
        QVariantList bytes;
        unsigned index = 0;
        const auto channelBytes = s.depth == 16 ? 2u : 1u;
        for (auto &item : r.pixelBytes) {
            auto channel = index / channelBytes, byte = index % channelBytes;
            auto &producer = item.producer;
            auto bits = producer.bits;
            QString symbol, match;
            if (producer.distance) {
                symbol = QString("Length symbol %1 · distance symbol %2")
                                 .arg(producer.symbol)
                                 .arg(producer.distanceSymbol);
                match = QString("Match length %1 · distance %2")
                                .arg(producer.output.length())
                                .arg(producer.distance);
            } else if (producer.code.length())
                symbol = QString("Literal %1").arg(producer.symbol);
            else if (producer.number) {
                bits.begin += 8 * (item.at - producer.output.begin);
                bits.end = bits.begin + 8;
                symbol = "Stored payload";
            }
            bytes.append(QVariantMap{
                    { "at", double(item.at) },
                    { "name", label(channel, byte) },
                    { "channel", channel },
                    { "byte", byte },
                    { "prediction", item.prediction },
                    { "result", item.result },
                    { "residual", item.residual },
                    { "hex", hex(item.residual) },
                    { "signedByte",
                      item.residual < 128 ? int(item.residual) : int(item.residual) - 256 },
                    { "token", double(producer.number) },
                    { "operation", producer.number ? op(producer) : "Unavailable" },
                    { "match", match },
                    { "symbol", symbol },
                    { "bits", producer.number ? span(bits) : QString() },
                    { "block", double(producer.block) } });
            ++index;
        }
        m["pixelBytes"] = bytes;
        m["activeByte"] = label(v.channel, v.byte);
        m["sample"] = r.sample;
        m["sequence"] = double(r.sequence);
        m["left"] = r.left;
        m["above"] = r.above;
        m["corner"] = r.corner;
        m["residual"] = r.residual;
        m["result"] = r.result;
        m["prediction"] = r.prediction;
        m["rgba"] = hex(r.rgba, 8);
        m["colors"] = QString::fromStdString(r.colors);
        m["pixel"] = QString("(%1, %2) %3 · %4")
                             .arg(v.x)
                             .arg(v.y)
                             .arg(label(v.channel, v.byte))
                             .arg(r.sample);
        m["geometry"] = QString("%1scanline %2 · column %3 · stride to left %4 B\nRaster @ %5 · "
                                "scanline stream @ %6")
                                .arg(s.adam ? QString("Adam7 pass %1 · ").arg(r.pass) : QString())
                                .arg(r.line)
                                .arg(r.col)
                                .arg(r.distance)
                                .arg(r.raster)
                                .arg(r.filtered);
        if (s.depth && s.depth < 8 && r.dx && v.x < width) {
            // Count preceding columns in the same byte and the remaining
            // samples at this pass's horizontal stride. Padding is not data.
            unsigned capacity = 8 / s.depth;
            samples = std::min(capacity, r.col % capacity + 1 + (width - 1 - v.x) / r.dx);
            m["samplesInByte"] = samples;
            m["packed"] = QString("bits %1…%2 · %3 samples")
                                  .arg(r.shift + s.depth - 1)
                                  .arg(r.shift)
                                  .arg(samples);
            m["geometry"] = m["geometry"].toString()
                    + QString("\nPacked bits %1…%2 (LSB = 0) · %3 trailing pad bits in row · %4 in "
                              "this byte")
                              .arg(r.shift + s.depth - 1)
                              .arg(r.shift)
                              .arg(r.padding)
                              .arg(samples == 1 ? QString("1 sample")
                                                : QString("%1 samples").arg(samples));
        }
        int signedByte = r.residual < 128 ? int(r.residual) : int(r.residual) - 256;
        m["signedByte"] = signedByte;
        m["formula"] = encoding ? QString("(%1 − %2) mod 256 = %3 · residual 0x%4")
                                          .arg(r.result)
                                          .arg(r.prediction)
                                          .arg(r.residual)
                                          .arg(hex(r.residual))
                                : QString("(%1 + %2) mod 256 = %3 · residual 0x%4")
                                          .arg(r.prediction)
                                          .arg(r.residual)
                                          .arg(r.result)
                                          .arg(hex(r.residual));
    }
    QStringList scores;
    for (unsigned i = 0; i < 5; i++)
        scores << QString("%1 %2").arg(filters[int(i)]).arg(r.scores[i]);
    m["scores"] = scores.join(" · ") + " → " + filters.value(int(r.adaptive));
    QVariantList cells;
    for (auto &b : r.scan) {
        bool selected = std::ranges::any_of(
                r.intervals, [&](Range interval) { return interval.contains(b.at); });
        cells.append(QVariantMap{ { "at", double(b.at) },
                                  { "row", double(b.row) },
                                  { "line", b.line },
                                  { "pass", b.pass },
                                  { "marker", bool(b.marker) },
                                  { "channel", b.channel },
                                  { "byte", b.byte },
                                  { "name", b.marker ? "F" : label(b.channel, b.byte) },
                                  { "hex", hex(b.value) },
                                  { "selected", selected },
                                  { "produced", t.output.contains(b.at) } });
    }
    m["scan"] = cells;
    if (t.number) {
        // Align the output and its source without spanning the intervening
        // distance. Future overlapping reads are in the same scan window.
        QVariantList pairs;
        for (auto &item : r.scan) {
            if (!t.output.contains(item.at) || item.at + 2 < r.filtered || item.at > r.filtered + 2)
                continue;
            QVariantMap pair{ { "at", double(item.at) }, { "hex", hex(item.value) } };
            if (t.distance) {
                Offset source = item.at - t.distance;
                if (source < r.historyStart)
                    continue;
                if (source < r.filtered)
                    pair["source"] = hex(
                            std::to_integer<unsigned>(r.history[size_t(source - r.historyStart)]));
                else if (source >= r.scan.front().at)
                    pair["source"] = hex(r.scan[size_t(source - r.scan.front().at)].value);
                else
                    continue;
            }
            pairs.append(pair);
        }
        m["pairs"] = pairs;
    }
    QStringList intervals;
    for (auto interval : r.intervals)
        intervals << span(interval);
    m["intervals"] = intervals.join(" ");
    m["operation"] = t.number
            ? QString(encoding ? "%1 #%2 · %3 · event %4 · input %5"
                               : "%1 #%2 · %3 · event %4 · output %5")
                      .arg(op(t))
                      .arg(t.number)
                      .arg(t.output.length() > 1 || samples > 1 ? "shared" : "direct")
                      .arg(t.sequence)
                      .arg(span(t.output))
            : QString("Producer unavailable");
    if (t.number) {
        if (!t.distance)
            m["copy"] = QString("%1 byte %2").arg(op(t)).arg(r.isMarker ? r.filter : r.residual);
        else if (encoding)
            m["copy"] = QString("Repeated bytes %1 → length %2 · distance %3%4")
                                .arg(span(t.output))
                                .arg(t.output.length())
                                .arg(t.distance)
                                .arg(t.distance < t.output.length() ? " · overlap" : "");
        else
            m["copy"] = QString("Length %1 · distance %2 · %3 → %4 (+%5)%6")
                                .arg(t.output.length())
                                .arg(t.distance)
                                .arg(r.copiedMarker ? QString("filter marker @ %1")
                                                              .arg(r.filtered - t.distance)
                                                    : QString::number(r.filtered - t.distance))
                                .arg(r.filtered)
                                .arg(r.filtered - t.output.begin)
                                .arg(t.distance < t.output.length() ? " · overlapping copy" : "");
        QStringList paths;
        if (t.code.length()) {
            auto path = [&](unsigned alphabet, unsigned symbol, Range bits, Offset next) {
                auto digits = code(r.widths[alphabet], symbol);
                m[alphabet == 1 ? "literalCode" : "distanceCode"] = digits;
                auto extra = QString::fromStdString(r.ribbon).mid(
                        qsizetype(bits.end - t.bits.begin), qsizetype(next - bits.end));
                m[alphabet == 1 ? "lengthExtra" : "distanceExtra"] = extra;
                QStringList branches;
                for (auto ch : digits)
                    branches << QString(ch);
                paths << QString(encoding ? "%1 %2 → %3 %4 · extra %5" : "%3 → %1 %2 %4 · extra %5")
                                 .arg(alphabet == 1 ? "Literal/length" : "Distance")
                                 .arg(symbol)
                                 .arg(branches.join(" › "))
                                 .arg(span(bits))
                                 .arg(span({ bits.end, next }));
            };
            path(1, t.symbol, t.code, t.distance ? t.distanceCode.begin : t.bits.end);
            if (t.distance)
                path(2, t.distanceSymbol, t.distanceCode, t.bits.end);
        }
        m["path"] =
                paths.isEmpty() ? QString("Stored block · direct payload byte") : paths.join("\n");
        auto bits = t.bits;
        if (!t.code.length()) {
            bits.begin += 8 * (r.filtered - t.output.begin);
            bits.end = bits.begin + 8;
        }
        m["logical"] = QString("Exact · IDAT bits %1 · block %2%3")
                               .arg(span(bits))
                               .arg(t.block)
                               .arg(r.replayed ? " · replayed" : "");
        QVariantList parts;
        auto ribbon = QString::fromStdString(r.ribbon);
        for (auto part : r.fragments) {
            parts.append(QVariantMap{ { "at", double(part.begin) },
                                      { "file", QString::number(part.begin / 8) },
                                      { "text",
                                        QString("File %1.%2 · %3")
                                                .arg(part.begin / 8)
                                                .arg(part.begin % 8)
                                                .arg(ribbon.left(qsizetype(part.length()))) } });
            ribbon.remove(0, qsizetype(part.length()));
        }
        m["parts"] = parts;
    }
    QVariantList tokens;
    for (auto &item : r.tokens)
        tokens.append(QVariantMap{
                { "n", double(item.number) },
                { "label",
                  QString("%1 %2").arg(op(item)).arg(
                          item.distance
                                  ? QString("%1/%2").arg(item.output.length()).arg(item.distance)
                                  : item.code.length()
                                  ? hex(item.symbol)
                                  : QString::number(item.output.length())) } });
    m["tokens"] = tokens;
    return m;
}
} // namespace
QVariantMap Controller::png() const
{
    if (!m_snapshot || !m_snapshot->png)
        return { };
    auto &s = *m_snapshot->png;
    QStringList counts;
    for (int i = 0; i < 5; ++i)
        counts << QString("%1 %2").arg(filters[i]).arg(s.filters[size_t(i)]);
    auto stats = QString("Packed raster %1 B · Scanlines %2 B · DEFLATE %3 B · IDAT %4 B · PNG %5 "
                         "B · raster/file %6×")
                         .arg(s.raster)
                         .arg(s.filtered)
                         .arg(s.zlib - 6)
                         .arg(s.zlib)
                         .arg(m_snapshot->size)
                         .arg(double(s.raster) / double(m_snapshot->size), 0, 'f', 3);
    auto distribution =
            QString("%1 tokens · blocks %2 stored / %3 fixed / %4 dynamic · %5 IDAT chunks · %6")
                    .arg(s.tokens)
                    .arg(s.types[0])
                    .arg(s.types[1])
                    .arg(s.types[2])
                    .arg(s.chunks)
                    .arg(counts.join(" · "));
    QString comparison = m_originalStats;
    if (m_filter >= 0)
        comparison += QString(" · Verified %1 PNG %2 B · IDAT bodies %3 B · %4 ms encoding")
                              .arg(filters[m_filter])
                              .arg(m_snapshot->size)
                              .arg(s.zlib)
                              .arg(m_snapshot->encodingMs, 0, 'f', 2);
    return { { "width", m_snapshot->width },
             { "height", m_snapshot->height },
             { "channels", channels(s) },
             { "depth", s.depth },
             { "adam", bool(s.adam) },
             { "filter", m_filter },
             { "pendingFilter", m_pendingFilter.value_or(-2) },
             { "failure", m_pngFailure },
             { "stats", stats },
             { "distribution", distribution },
             { "comparison", comparison },
             { "filtered", double(s.filtered) },
             { "rows", double(s.rows) },
             { "blocks", double(s.blocks) },
             { "tokens", double(s.tokens) },
             { "run", QString::number(m_generation) } };
}
QVariantMap Controller::sampleCursor() const
{
    // Input follows the latest requested sample, including requests that
    // have superseded a reply still in flight. Details follow accepted replies.
    auto p = m_query.pixel;
    return { { "x", p.x },
             { "y", p.y },
             { "channel", m_query.channel() },
             { "byte", p.byte },
             { "gw", m_query.groupWidth },
             { "gh", m_query.groupHeight },
             { "editable", m_query.locate == Locate::Pixel } };
}
void Controller::resetPoint()
{
    m_preservePan = false;
    m_displayedSample.reset();
    m_selectionPending = false;
    m_pinned = false;
    m_hoverId = 0;
    m_hoverText.clear();
    m_point.clear();
    m_pngScope.clear();
    m_breadcrumb.reset();
    m_viewport.clear();
    m_reply = { };
    m_resolving = false;
    emit pinned();
    emit cursorChanged();
    emit pointChanged();
    emit resolvingChanged();
    emit hoverChanged();
}
void Controller::submit()
{
    if (!hasImage() || m_busy)
        return;
    m_hoverId = 0;
    if (!m_hoverText.isEmpty()) {
        m_hoverText.clear();
        emit hoverChanged();
    }
    m_resolving = true;
    m_tileX = m_tileY = 0;
    m_replayed = false;
    m_viewport.clear();
    requestTile();
    emit cursorChanged();
    emit resolvingChanged();
}
void Controller::requestTile()
{
    // One bounded reply at a time. A new selection or viewport invalidates
    // both the in-flight tile and any partially assembled frame.
    m_query.request = ++m_serial;
    auto q = m_query;
    q.step = std::max(1u, q.step);
    q.left += m_tileX * q.step;
    q.top += m_tileY * q.step;
    q.width = std::min(512u, q.width - m_tileX);
    q.height = std::min(512u, q.height - m_tileY);
    m_worker.png(q);
}
QVariantMap Controller::breadcrumb() const
{
    if (!m_breadcrumb)
        return { };
    auto p = m_breadcrumb->pixel;
    return { { "x", p.x },
             { "y", p.y },
             { "c", m_breadcrumb->channel() },
             { "b", p.byte },
             { "gw", m_breadcrumb->groupWidth },
             { "gh", m_breadcrumb->groupHeight } };
}
void Controller::remember()
{
    if (!m_breadcrumb && m_pinned && m_query.locate == Locate::Pixel) {
        m_breadcrumb = m_query;
        emit rememberStage();
    }
}
void Controller::followPixel(int x, int y)
{
    remember();
    auto origin = m_breadcrumb;
    pin(x, y, m_query.channel(), int(m_query.pixel.byte));
    m_breadcrumb = origin;
    emit cursorChanged();
}
void Controller::refine(int channel, int byte)
{
    if (m_query.locate != Locate::Pixel || !m_pinned)
        return;
    selectPixel(int(m_query.pixel.x), int(m_query.pixel.y), channel, byte, int(m_query.groupWidth),
                int(m_query.groupHeight), true);
}
void Controller::pin(int x, int y, int channel, int byte, int width, int height)
{
    selectPixel(x, y, channel, byte, width, height, false);
}
void Controller::selectPixel(int x, int y, int channel, int byte, int width, int height,
                             bool refining)
{
    if (!hasImage() || m_busy || unsigned(x) >= m_snapshot->width
        || unsigned(y) >= m_snapshot->height
        || (channel != -1
            && unsigned(channel)
                    >= (m_snapshot->qoi ? m_snapshot->qoi->channels : m_snapshot->png->channels))
        || unsigned(byte) > unsigned(m_snapshot->png && m_snapshot->png->depth == 16))
        return;
    if (!refining) {
        m_breadcrumb.reset();
        m_query.scanFrom = UINT64_MAX;
    }
    m_pngScope.clear();
    emit pinned();
    m_pinned = true;
    m_preservePan = false;
    m_selectionPending = true;
    m_query.combined = channel == -1;
    m_query.pixel = { unsigned(x), unsigned(y), unsigned(std::max(channel, 0)), unsigned(byte) };
    m_query.groupWidth = std::clamp(unsigned(width), 1u, 64u);
    m_query.groupHeight = std::clamp(unsigned(height), 1u, 64u);
    m_query.locate = Locate::Pixel;
    submit();
}
void Controller::hover(int x, int y)
{
    if (!hasImage() || m_busy || unsigned(x) >= m_snapshot->width
        || unsigned(y) >= m_snapshot->height) {
        m_hoverId = 0;
        m_hoverText.clear();
        emit hoverChanged();
        return;
    }
    if (m_resolving || m_busy)
        return;
    auto q = m_query;
    q.request = m_hoverId = ++m_serial;
    q.locate = Locate::Hover;
    q.pixel.x = unsigned(x);
    q.pixel.y = unsigned(y);
    m_worker.png(q);
}
void Controller::viewport(int left, int top, int width, int height, int step)
{
    if (!hasImage() || left < 0 || top < 0 || width <= 0 || height <= 0 || step <= 0
        || step > (1 << 20) || unsigned(left) >= m_snapshot->width
        || unsigned(top) >= m_snapshot->height)
        return;
    auto old = m_query;
    m_query.left = unsigned(left);
    m_query.top = unsigned(top);
    m_query.step = unsigned(step);
    m_query.width =
            std::min(unsigned(width), 1 + (m_snapshot->width - 1 - m_query.left) / m_query.step);
    m_query.height =
            std::min(unsigned(height), 1 + (m_snapshot->height - 1 - m_query.top) / m_query.step);
    // Keep a finite staging buffer even for extremely large displays.
    if (Offset(m_query.width) * m_query.height > (4 << 20)) {
        m_query.width = m_query.height = 0;
        m_query.step = 0;
    }
    if (!(old == m_query))
        submit();
}
void Controller::locate(int by, int at)
{
    if (!hasImage() || m_busy || by < 1 || by > int(Locate::Sequence) || at < 0)
        return;
    navigate(Locate(by), unsigned(at));
}
void Controller::navigate(Locate by, Offset at)
{
    // Scrubbing and picking another opcode create a new pin. A file jump
    // can return to the exact output within a shared RUN.
    if (m_snapshot->qoi && (by == Locate::Token || by == Locate::Sequence))
        m_breadcrumb.reset();
    else
        remember();
    m_pngScope.clear();
    emit pinned();
    m_pinned = true;
    m_preservePan = false;
    m_selectionPending = true;
    m_query.groupWidth = m_query.groupHeight = 1;
    m_query.scanFrom = UINT64_MAX;
    m_query.locate = by;
    m_query.at = at;
    submit();
}
void Controller::unpin()
{
    m_pngScope.clear();
    m_preservePan = false;
    m_displayedSample.reset();
    m_selectionPending = false;
    emit pinned();
    m_pinned = false;
    m_point["pinned"] = false;
    m_point.remove("error");
    m_point.remove("blockOnly");
    m_point.remove("markerOnly");
    m_input.select(nullptr);
    m_output.select(nullptr);
    m_selected = nullptr;
    m_hoverId = 0;
    // A normal viewport refresh can finish unpinned. A pending reverse
    // lookup needs replacing so that its destination never becomes current.
    if (m_query.locate != Locate::Pixel) {
        m_query.locate = Locate::Pixel;
        if (m_resolving)
            submit();
    }
    emit cursorChanged();
    emit pointChanged();
    emit selected();
}
void Controller::pngRun(int filter)
{
    if (browser() || !hasImage() || filter < -1 || filter > (m_snapshot->qoi ? 0 : 4)
        || m_pendingFilter == filter || (!m_pendingFilter && filter < 0 && m_filter < 0))
        return;

    // Retain the inspector and its viewport. Only sample coordinates are
    // portable between runs. Markers and empty blocks fall back to the pin.
    ++m_generation;
    m_pendingFilter = filter;
    m_pngFailure.clear();
    m_busy = true;
    auto format = m_snapshot->qoi ? "QOI" : "PNG";
    m_message = QString(filter < 0 ? "Restoring original %1…" : "Encoding and verifying %1…")
                        .arg(format);
    emit changed();
    auto origin = m_breadcrumb;
    bool pinnedBefore = m_pinned && m_query.locate == Locate::Pixel;
    if (!pinnedBefore) {
        // A pending stream lookup has no sample coordinates of its own.
        // Keep the displayed sample and its return link. Only a confirmed
        // marker or empty block needs to consume the return link.
        const auto &sample = m_displayedSample ? m_displayedSample : origin;
        if (sample) {
            m_query.combined = sample->combined;
            m_query.pixel = sample->pixel;
            m_query.groupWidth = sample->groupWidth;
            m_query.groupHeight = sample->groupHeight;
            pinnedBefore = true;
            if (!m_displayedSample)
                origin.reset();
        }
    }
    resetPoint();
    m_breadcrumb = origin;
    m_query.scanFrom = UINT64_MAX;
    m_query.locate = Locate::Pixel;
    m_query.at = 0;
    m_query.run = m_generation;
    m_pinned = m_selectionPending = m_preservePan = pinnedBefore;
    emit cursorChanged();
    Job job{ m_generation, { }, m_snapshot->format, m_limits };
    job.pngFilter = filter;
    m_worker.open(std::move(job));
}
void Controller::acceptPng(PngReply reply)
{
    if (!hasImage() || reply.generation != m_query.generation || reply.run != m_generation)
        return;
    if (m_hoverId && reply.request == m_hoverId) {
        auto names = imageInfo()["channels"].toStringList();
        QStringList values;
        for (int i = 0; i < names.size(); ++i)
            if (m_query.combined || i == m_query.channel())
                values << names[i] + " " + QString::number(reply.channels[size_t(i)]);
        m_hoverText = QString("(%1, %2) · %3 · RGBA #%4")
                              .arg(reply.pixel.x)
                              .arg(reply.pixel.y)
                              .arg(values.join("  "), hex(reply.rgba, 8));
        if (!m_query.combined && m_snapshot->png)
            m_hoverText += QString(" · residual %1").arg(reply.residual);
        emit hoverChanged();
        return;
    }
    if (reply.request != m_query.request)
        return;
    m_replayed |= bool(reply.replayed);
    auto &tile = reply.tile;
    if (reply.error.empty() && m_query.width && m_query.height) {
        constexpr unsigned stride = PngTile::stride;
        if (tile.width != std::min(512u, m_query.width - m_tileX)
            || tile.height != std::min(512u, m_query.height - m_tileY)
            || tile.data.size() != tile.width * tile.height * stride || tile.step != m_query.step
            || tile.left != m_query.left + m_tileX * tile.step
            || tile.top != m_query.top + m_tileY * tile.step) {
            reply.error = "Incomplete image viewport";
        } else {
            if (m_viewport.isEmpty())
                m_viewport.resize(m_query.width * m_query.height * stride);
            for (unsigned row = 0; row < tile.height; ++row)
                std::copy_n(reinterpret_cast<const char *>(tile.data.data())
                                    + row * tile.width * stride,
                            tile.width * stride,
                            m_viewport.data()
                                    + ((m_tileY + row) * m_query.width + m_tileX) * stride);
            m_tileX += tile.width;
            if (m_tileX == m_query.width) {
                m_tileX = 0;
                m_tileY += tile.height;
            }
            if (m_tileY < m_query.height) {
                requestTile();
                return;
            }
        }
    }
    m_resolving = false;
    bool reveal = std::exchange(m_selectionPending, false);
    bool preservePan = std::exchange(m_preservePan, false);
    reply.replayed = m_replayed;
    m_displayedSample.reset();
    m_reply = std::move(reply);
    auto &r = m_reply;
    if (m_snapshot->qoi && !r.qoi && r.error.empty())
        r.error = "Missing QOI packet";
    if (!r.error.empty()) {
        m_query.locate = Locate::Pixel;
        m_selected = nullptr;
        m_point["error"] = QString::fromStdString(r.error);
        m_point["pinned"] = false;
        m_point.remove("blockOnly");
        m_point.remove("markerOnly");
        m_point["parts"] = QVariantList{ };
        m_pinned = false;
        m_input.select(nullptr);
        emit selected();
        emit cursorChanged();
        emit pointChanged();
        emit resolvingChanged();
        return;
    }
    if ((m_snapshot->png || m_query.locate == Locate::Raster) && m_query.locate != Locate::Pixel
        && m_query.locate != Locate::Sequence && !r.isMarker && !r.blockOnly())
        m_query.combined = false;
    m_query.pixel = r.pixel;
    m_query.locate = r.blockOnly() ? Locate::Block : r.isMarker ? Locate::Filtered : Locate::Pixel;
    m_query.at = r.blockOnly() ? r.token.block : r.filtered;
    if (m_pinned && m_query.locate == Locate::Pixel)
        m_displayedSample = m_query;
    if (m_snapshot->qoi) {
        m_point = qoiDetails(r);
        neighborhood(m_point, imageInfo()["channels"].toStringList(), m_snapshot->width,
                     m_snapshot->height, r);
    } else {
        m_point = pointDetails(*m_snapshot->png, m_snapshot->width, m_snapshot->height, r,
                               m_query.combined, m_filter >= 0);
    }
    if (!m_query.step)
        m_point["error"] = "Viewport exceeds 4 million samples · zoom in or reduce window size";
    m_point["pinned"] = m_pinned;
    m_point["gw"] = m_query.groupWidth;
    m_point["gh"] = m_query.groupHeight;
    m_point["tile"] = std::move(m_viewport);
    Bytes().swap(r.tile.data);
    m_point["tx"] = m_query.left;
    m_point["ty"] = m_query.top;
    m_point["tw"] = m_query.width;
    m_point["th"] = m_query.height;
    m_point["step"] = m_query.step;
    // Tile and scan-window refreshes keep the same instruction. Reapplying
    // the pin would steal file focus from a later IDAT fragment.
    if (reveal && m_pinned) {
        m_selected = nullptr;
        m_alternatives.clear();
        if (!r.fragments.empty()) {
            auto bit = r.fragments.front().begin;
            if (r.qoi) {
                auto pixels = r.qoi->packet.pixels;
                auto bits = m_snapshot->qoi->channels * 8;
                m_output.fragments({ { pixels.begin * bits, pixels.end * bits } });
                auto hit = std::ranges::lower_bound(m_wire, bit, { },
                                                    [](const Entry &e) { return e.range.begin; });
                if (hit != m_wire.end() && hit->range.begin == bit)
                    m_selected = hit->node;
            } else {
                auto hit = std::ranges::find_if(m_snapshot->nodes, [&](auto &n) {
                    return n.kind == Kind::Packet && n.bits.contains(bit);
                });
                if (hit == m_snapshot->nodes.end())
                    hit = std::ranges::find_if(m_snapshot->nodes, [&](auto &n) {
                        return n.label == "IDAT" && n.bits.contains(bit);
                    });
                if (hit != m_snapshot->nodes.end())
                    m_selected = &*hit;
            }
            m_input.fragments(r.fragments);
            emit scroll(m_input.reveal(bit / 8), r.isMarker ? -1 : m_output.reveal(r.raster));
        } else
            m_input.select(nullptr);
        emit selected();
    }
    emit cursorChanged();
    emit pointChanged();
    emit resolvingChanged();
    if (reveal && m_pinned && !r.blockOnly() && !preservePan)
        emit revealPixel(int(r.pixel.x), int(r.pixel.y));
}
void Controller::rowWindow(int from)
{
    if (!m_snapshot || !m_snapshot->png)
        return;
    auto start = from < 0 ? UINT64_MAX : Offset(from);
    if (start != m_query.scanFrom && (from < 0 || start < m_snapshot->png->filtered)) {
        m_query.scanFrom = start;
        submit();
    }
}
QVariantMap Controller::pngLink(QString offset, int group)
{
    if (!m_snapshot || !m_snapshot->png || m_busy || m_selectionPending)
        return { };
    // Resolve links against the accepted worker reply. Structural fields
    // have a wire mask, but no output instruction or pixel.
    QVariantMap link;
    if (group < 0) {
        for (auto chunk : chunks())
            if (chunk.toMap().value("file") == offset) {
                link = chunk.toMap();
                break;
            }
    } else {
        link = m_point.value("bitGroups").toList().value(group).toMap();
    }
    if (link.isEmpty() || link.value("file") != offset)
        return { };
    Offset at = offset.toULongLong();
    unsigned bit = link.value("bit").toUInt();
    if (!link.value("selected").toBool() || group < 0) {
        auto begin = at * 8 + bit;
        auto length = group < 0 ? link.value("size").toULongLong() * 8
                                : Offset(link.value("bits").toString().size());
        remember();
        unpin();
        m_alternatives.clear();
        m_pngScope = QString("%1 · file bits %2\nEnclosing structure · no unique pixel link.")
                             .arg(link.value("name").toString(), span({ begin, begin + length }));
        m_input.fragments({ { begin, begin + length } });
        emit selected();
    }
    return { { "row", m_input.reveal(at) }, { "column", int(at % 8) }, { "bit", bit } };
}
QVariantList Controller::chunks() const
{
    QVariantList result;
    if (!m_snapshot || !m_snapshot->png)
        return result;
    auto &r = m_reply;
    auto bit = r.fragments.empty()
            ? (r.header.fragments.empty() ? 0 : r.header.fragments.front().begin)
            : r.fragments.front().begin;
    // Keep at most twelve neighbors either side of the instruction, even
    // when the file splits every compressed byte into its own chunk.
    int after = 0;
    size_t linked = 0;
    for (auto &node : m_snapshot->nodes) {
        if (node.kind != Kind::Scope || node.parent || node.label.size() != 4)
            continue;
        if (node.bits.end <= bit && result.size() >= 12)
            result.removeFirst();
        if (node.bits.begin > bit && ++after > 12)
            break;
        bool selected = std::ranges::any_of(
                r.fragments, [&](auto part) { return node.bits.contains(part.begin); });
        if (selected)
            ++linked;
        result.append(QVariantMap{ { "name", QString::fromStdString(node.label) },
                                   { "file", QString::number(node.bits.begin / 8) },
                                   { "size", QString::number(node.bits.length() / 8) },
                                   { "selected", selected } });
    }
    if (linked < r.chunks.size()) {
        result.clear();
        for (auto chunk : r.chunks)
            result.append(QVariantMap{ { "name", "IDAT" },
                                       { "file", QString::number(chunk.begin) },
                                       { "size", QString::number(chunk.length()) },
                                       { "selected", true } });
    }
    return result;
}
QVariantList Controller::historyBins() const
{
    QVariantList result;
    const auto &bytes = m_reply.history;
    auto stride = (bytes.size() + 127) / 128;
    for (size_t i = 0; i < bytes.size(); i += stride) {
        auto end = std::min(i + stride, bytes.size());
        unsigned total = 0;
        for (auto j = i; j < end; ++j)
            total += std::to_integer<unsigned>(bytes[j]);
        result.append(double(total) / double(end - i) / 255.);
    }
    return result;
}
QString Controller::history(int index) const
{
    auto &r = m_reply;
    if (index < 0 || size_t(index) >= r.history.size())
        return { };
    return QString("%1 · %2")
            .arg(r.historyStart + unsigned(index))
            .arg(hex(std::to_integer<unsigned>(r.history[size_t(index)])));
}
QStringList Controller::codebook(int alphabet) const
{
    QStringList result;
    if (alphabet < 0 || alphabet > 2)
        return result;
    auto &widths = m_reply.widths[size_t(alphabet)];
    for (unsigned i = 0; i < widths.size(); ++i)
        result.append(code(widths, i));
    return result;
}
QStringList Controller::codes(int alphabet, QString find) const
{
    QStringList result;
    const auto words = codebook(alphabet);
    for (int i = 0; i < words.size(); ++i)
        if (!words[i].isEmpty()) {
            auto line = QString("%1 · %2").arg(i).arg(words[i]);
            if (line.contains(find))
                result << line;
        }
    return result;
}
} // namespace dacoviewer
