#ifndef DACOVIEWER_PROTOCOL_H
#define DACOVIEWER_PROTOCOL_H
#include <dacoviewer/qoi.h>
#include <cstring>
#include <type_traits>

// Both endpoints are compiled for the same little-endian wasm32 target.
namespace dacoviewer::protocol {
constexpr size_t maxBytes = 65536;
constexpr unsigned batchSize = 32;
enum class Type : uint8_t { Header, Records, Preview, Complete, Page, PngPart, PngEnd };
struct Writer
{
    Bytes bytes;
    void raw(const void *p, size_t n)
    {
        if (n) {
            auto b = static_cast<const Byte *>(p);
            bytes.insert(bytes.end(), b, b + n);
        }
    }
    template <typename T>
    void scalar(const T &v)
    {
        static_assert(std::is_arithmetic_v<T> || std::is_enum_v<T>);
        raw(&v, sizeof(v));
    }
    template <typename... Ts>
    void operator()(const Ts &...values)
    {
        (scalar(values), ...);
    }
    template <typename T>
    void string(const T &value, size_t = 0)
    {
        scalar(uint32_t(value.size()));
        raw(value.data(), value.size());
    }
};
struct Reader
{
    std::span<const Byte> bytes;
    bool ok = true;
    template <typename T>
    void scalar(T &v)
    {
        static_assert(std::is_arithmetic_v<T> || std::is_enum_v<T>);
        if (bytes.size() < sizeof(v)) {
            ok = false;
            return;
        }
        std::memcpy(&v, bytes.data(), sizeof(v));
        bytes = bytes.subspan(sizeof(v));
    }
    template <typename... Ts>
    void operator()(Ts &...values)
    {
        (scalar(values), ...);
    }
    template <typename T>
    void string(T &value, size_t limit = 0)
    {
        uint32_t size = 0;
        scalar(size);
        if (size > (limit ? limit
                            : std::is_same_v<T, Bytes> ? 112 * 112 * 4
                                                       : 512)
            || size > bytes.size()) {
            ok = false;
            return;
        }
        value.resize(size);
        if (size)
            std::memcpy(value.data(), bytes.data(), size);
        bytes = bytes.subspan(size);
    }
    bool done() const { return ok && bytes.empty(); }
};
template <typename IO>
void header(IO &io, Analysis &a)
{
    io(a.size, a.format, a.status, a.omitted, a.firstOmitted, a.frames, a.expected, a.consumed,
       a.logicalBits, a.reserved, a.decoded, a.delivered, a.verified, a.validatedFrames, a.blocks,
       a.members, a.code, a.field);
    io(a.unit, a.width, a.height, a.thumbWidth, a.thumbHeight);
    io.string(a.description);
    io.string(a.thumbnail);
    io.string(a.diagnostic);
    Offset error = a.errorBit.value_or(UINT64_MAX);
    io(error);
    if (error != UINT64_MAX)
        a.errorBit = error;
    io(a.stats.framing, a.stats.packet, a.stats.unknown);
    for (auto *h : { &a.stats.wire, &a.stats.plain }) {
        io(h->count);
        for (auto &value : h->frequency)
            io(value);
    }
    unsigned qoi = bool(a.qoi);
    io(qoi);
    if (qoi) {
        if (!a.qoi)
            a.qoi = std::make_shared<QoiSummary>();
        auto &s = *a.qoi;
        io(s.channels, s.colorspace, s.packets, s.runPixels);
        for (auto &v : s.counts)
            io(v);
    }
    unsigned png = bool(a.png);
    io(png);
    if (png) {
        if (!a.png)
            a.png = std::make_shared<PngSummary>();
        auto &s = *a.png;
        io(s.depth, s.channels, s.indexed, s.adam, s.raster, s.filtered, s.zlib, s.rows, s.tokens,
           s.blocks, s.chunks);
        for (auto &v : s.filters)
            io(v);
        for (auto &v : s.types)
            io(v);
    }
}
template <typename IO>
void record(IO &io, Node &n)
{
    uint8_t verified = n.verified;
    io(n.id, n.parent, n.kind, n.bits.begin, n.bits.end, n.value, n.output.begin, n.output.end,
       n.order, n.mapping, verified, n.sequence, n.member, n.block, n.dependency.begin,
       n.dependency.end, n.codeBits.begin, n.codeBits.end, n.distanceBits.begin,
       n.distanceBits.end);
    n.verified = verified == 1;
    io.string(n.label);
    io.string(n.text);
    io.string(n.widths);
}
template <class IO>
void query(IO &io, PngQuery &q)
{
    auto &p = q.pixel;
    io(q.generation, q.run, q.request, p.x, p.y, p.channel, p.byte, q.locate, q.at, q.left, q.top,
       q.width, q.height, q.step, q.groupWidth, q.groupHeight, q.scanFrom);
}
template <class IO>
void pngReply(IO &io, PngReply &r)
{
    auto &p = r.pixel;
    io(r.generation, r.run, r.request, p.x, p.y, p.channel, p.byte, r.sample, r.rgba, r.shift,
       r.padding, r.pass, r.col, r.line, r.dx, r.dy, r.distance, r.row, r.marker, r.filtered,
       r.raster, r.filter, r.left, r.above, r.corner, r.prediction, r.residual, r.result,
       r.adaptive, r.isMarker, r.replayed, r.sequence);
    for (auto &v : r.scores)
        io(v);
    io.string(r.colors);
    io.string(r.construction, 32768);
    io.string(r.ribbon);
    io.string(r.error);
    for (auto &v : r.widths)
        io.string(v);
    auto token = [&](Instruction &t) {
        io(t.number, t.sequence, t.block, t.output.begin, t.output.end, t.bits.begin, t.bits.end,
           t.code.begin, t.code.end, t.distanceCode.begin, t.distanceCode.end, t.distance, t.symbol,
           t.distanceSymbol);
    };
    token(r.token);
    auto &c = r.copied;
    io(c.x, c.y, c.channel, c.byte, r.copiedMarker, r.historyStart);
    io.string(r.history, 32768);
    auto vector = [&](auto &v, unsigned limit, auto item) {
        unsigned n = unsigned(v.size());
        io(n);
        if constexpr (std::is_same_v<IO, Reader>) {
            if (n > limit) {
                io.ok = false;
                return;
            }
            v.resize(n);
        }
        for (auto &entry : v)
            item(entry);
    };
    auto span = [&](Range &v) { io(v.begin, v.end); };
    vector(r.fragments, 16, span);
    vector(r.intervals, 448, span);
    vector(r.chunks, 16, span);
    vector(r.scan, 96, [&](ScanByte &v) {
        io(v.at, v.row, v.value, v.channel, v.byte, v.marker, v.pass, v.line);
    });
    vector(r.pixelBytes, 8, [&](PixelByte &v) {
        io(v.at, v.prediction, v.residual, v.result);
        token(v.producer);
    });
    vector(r.tokens, 25, token);
    vector(r.blocks, 25, [&](Block &v) {
        io(v.number, v.bits.begin, v.bits.end, v.output.begin, v.output.end, v.type);
    });
    for (auto &cell : r.neighborhood) {
        io(cell.sample, cell.rgba);
        for (auto &v : cell.channels)
            io(v);
    }
    for (auto &channel : r.channels)
        io(channel);
    for (auto *field : { &r.header, &r.eob, &r.paddingBits }) {
        io(field->begin);
        io.string(field->bits, 48);
        vector(field->fragments, 8, span);
    }
    unsigned qoi = bool(r.qoi);
    io(qoi);
    if (qoi) {
        if (!r.qoi)
            r.qoi = std::make_shared<QoiStep>();
        auto &s = *r.qoi;
        auto packet = [&](QoiPacket &v) {
            io(v.op, v.number);
            span(v.file);
            span(v.pixels);
            for (auto &b : v.bytes)
                io(b);
        };
        packet(s.packet);
        vector(s.neighbors, 25, packet);
        for (auto &entry : s.before)
            io(entry.rgba, entry.origin);
        io(s.previous, s.current, s.write, s.replayFrom);
        for (auto &delta : s.delta)
            io(delta);
    }
    auto &t = r.tile;
    io(t.left, t.top, t.width, t.height, t.step);
    io.string(t.data, 512 * 512 * t.stride);
}
} // namespace dacoviewer::protocol
#endif
