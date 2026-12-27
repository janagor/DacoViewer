#include "qoidata.h"
#include "inspect.h"

namespace dacoviewer {
namespace {
constexpr unsigned radius = 12;
constexpr const char *names[] = { "Index", "Diff", "Luma", "Run", "RGB", "RGBA" };
unsigned channel(unsigned rgba, unsigned c)
{
    return (rgba >> (24 - 8 * c)) & 255;
}
unsigned slot(unsigned rgba)
{
    return (3 * channel(rgba, 0) + 5 * channel(rgba, 1) + 7 * channel(rgba, 2)
            + 11 * channel(rgba, 3))
            % 64;
}
bool readPacket(Wire bytes, const QoiCursor &state, Offset pixels, QoiPacket &p)
{
    if (state.file >= bytes.size() || state.pixel >= pixels)
        return false;
    auto input = bytes.subspan(size_t(state.file));
    unsigned tag = std::to_integer<unsigned>(input.front());
    p.op = tag == 255 ? QoiOp::RGBA : tag == 254 ? QoiOp::RGB : QoiOp(tag >> 6);
    auto n = p.op == QoiOp::Run ? 1 + (tag & 63) : 1;
    auto length = tag >= 254 ? tag - 250 : p.op == QoiOp::Luma ? 2u : 1u;
    if (length > input.size() || n > pixels - state.pixel)
        return false;
    p.number = state.packet;
    p.file = { state.file, state.file + length };
    p.pixels = { state.pixel, state.pixel + n };
    for (unsigned i = 0; i < length; ++i)
        p.bytes[i] = std::to_integer<uint8_t>(input[i]);
    return true;
}
void apply(QoiState &state, const QoiPacket &p, QoiStep *capture = nullptr)
{
    auto color = state.previous;
    auto &b = p.bytes;
    std::array<int, 3> delta{ };
    switch (p.op) {
    case QoiOp::Index:
        color = state.cache[b[0]].rgba;
        break;
    case QoiOp::Diff:
    case QoiOp::Luma:
        if (p.op == QoiOp::Diff)
            delta = { ((b[0] >> 4) & 3) - 2, ((b[0] >> 2) & 3) - 2, (b[0] & 3) - 2 };
        else {
            auto g = (b[0] & 63) - 32;
            delta = { g + (b[1] >> 4) - 8, g, g + (b[1] & 15) - 8 };
        }
        color &= 255;
        for (unsigned c = 0; c < 3; ++c)
            color |= unsigned(uint8_t(int(channel(state.previous, c)) + delta[c])) << (24 - 8 * c);
        break;
    case QoiOp::Run:
        break;
    case QoiOp::RGB:
    case QoiOp::RGBA:
        color = (unsigned(b[1]) << 24) | (unsigned(b[2]) << 16) | (unsigned(b[3]) << 8)
                | (p.op == QoiOp::RGB ? color & 255 : b[4]);
        break;
    }
    auto write = slot(color);
    if (capture) {
        capture->packet = p;
        capture->previous = state.previous;
        capture->current = color;
        capture->before = state.cache;
        capture->write = write;
        capture->delta = delta;
    }
    state.cache[write] = { color, p.pixels.end - 1 };
    state.previous = color;
    state.file = p.file.end;
    state.pixel = p.pixels.end;
    ++state.packet;
}
} // namespace

void traceQoi(Inspection &s, unsigned channels)
{
    auto &a = s.a;
    auto data = std::make_shared<QoiData>();
    data->width = a.width;
    data->height = a.height;
    auto &summary = data->summary;
    summary.channels = channels;
    summary.colorspace = unsigned(s.number(13, 1));
    const auto pixels = Offset(a.width) * a.height;
    // The initial state is implicit. Reserve at most a quarter of the metadata
    // budget for seeks. The tree and sparse index share the remaining cap.
    auto capacity = std::min<size_t>(4 << 20, a.remainingMetadata(s.limits) / 4) / sizeof(QoiState);
    const auto maximum = std::min(pixels, a.size - 14);
    const auto stride = std::max<Offset>(512, maximum / (capacity + 1) + 1);
    if (a.status == Status::Complete) {
        size_t count = (maximum - 1) / stride;
        data->checkpoints.reserve(count);
        a.extraMetadata += count * sizeof(QoiState);
    }
    QoiState state;
    std::array<QoiCursor, radius> recent{ };
    while (state.pixel < pixels) {
        if (state.packet % 512 == 0 && !s.active())
            return;
        QoiPacket p;
        if (!readPacket(s.bytes, state, pixels, p))
            break;
        if (a.status == Status::Complete && state.packet && state.packet % stride == 0) {
            state.stripStart = recent[state.packet % radius];
            data->checkpoints.push_back(state);
        }
        recent[state.packet % radius] = state;
        apply(state, p);
        auto type = unsigned(p.op);
        ++summary.counts[type];
        if (p.op == QoiOp::Run)
            summary.runPixels += p.pixels.length();
        Range output{ p.pixels.begin * channels, p.pixels.end * channels };
        if (!a.remainingRecords(s.limits))
            a.omit(0);
        else if (s.field(names[type], p.file.begin, p.file.length(), p.bytes[0], 0, Kind::Packet)) {
            auto &node = a.nodes.back();
            node.output = output;
            node.mapping = Mapping::Exact;
        }
        if (a.status == Status::Complete) {
            for (auto at = output.begin; at < output.end; ++at) {
                if (at >= a.preview.size()
                    || a.preview[size_t(at)]
                            != Byte(channel(state.previous, unsigned(at % channels))))
                    return a.fail(Status::Internal, "QOI replay disagrees with decoder");
            }
        }
    }
    auto end = state.file;
    if (state.pixel == pixels && end < a.size) {
        if (a.size - end < 8)
            s.field("Partial end marker", end, a.size - end);
        else if (s.number(end, 8, true) != 1)
            s.field("Invalid end marker", end, 8);
        else {
            s.field("End marker", end, 8);
            if (end + 8 < a.size)
                s.field("Trailing data", end + 8, a.size - end - 8);
        }
    }
    if (a.status != Status::Complete)
        return;
    if (state.pixel != pixels || end + 8 != a.size || s.number(end, 8, true) != 1
        || a.preview.size() != pixels * channels)
        return a.fail(Status::Internal, "QOI packet extent disagrees with decoder");
    summary.packets = state.packet;
    data->wire = std::move(s.bytes);
    data->raster = std::move(a.preview);
    a.qoi = std::make_shared<QoiSummary>(summary);
    a.qoiData = std::move(data);
}

PngReply explainQoi(const QoiData &d, const PngQuery &q, StopToken stop)
{
    PngReply r;
    r.generation = q.generation;
    r.run = q.run;
    r.request = q.request;
    auto fail = [&](const char *why) {
        r.error = why;
        r.qoi.reset();
        return std::move(r);
    };
    const auto pixels = Offset(d.width) * d.height;
    const auto channels = d.summary.channels;
    auto target = q.at;
    auto key = &QoiState::pixel;
    r.pixel = q.pixel;
    switch (q.locate) {
    case Locate::Token:
        key = &QoiState::packet;
        break;
    case Locate::FileBit:
        key = &QoiState::file;
        target /= 8;
        if (target < 14 || target >= d.wire.size() - 8)
            return fail("Framing byte · no pixel link");
        break;
    case Locate::Raster:
        r.pixel.channel = unsigned(target % channels);
        target /= channels;
        break;
    case Locate::Pixel:
    case Locate::Hover:
        if (q.pixel.x >= d.width || q.pixel.y >= d.height)
            return fail("Pixel outside image");
        target = Offset(q.pixel.y) * d.width + q.pixel.x;
        break;
    case Locate::Sequence:
        break;
    default:
        return fail("Unknown QOI lookup");
    }
    if (target >= (key == &QoiState::file            ? d.wire.size()
                           : key == &QoiState::pixel ? pixels
                                                     : d.summary.packets)
        || r.pixel.channel >= channels || r.pixel.byte)
        return fail("Selection outside QOI stream");
    auto sample = [&](Offset n, unsigned c) {
        size_t at = n * channels + c;
        return c < channels ? std::to_integer<unsigned>(d.raster[at]) : 255u;
    };
    auto color = [&](Offset n) {
        return (sample(n, 0) << 24) | (sample(n, 1) << 16) | (sample(n, 2) << 8) | sample(n, 3);
    };
    if (stop.stop_requested())
        return fail("Cancelled");
    if (q.locate == Locate::Hover) {
        for (unsigned c = 0; c < channels; ++c)
            r.channels[c] = sample(target, c);
        r.rgba = color(target);
        return r;
    }
    auto it = std::ranges::upper_bound(d.checkpoints, target, { }, key);
    auto state = it == d.checkpoints.begin() ? QoiState{ } : *std::prev(it);
    auto &step = *(r.qoi = std::make_shared<QoiStep>());
    step.replayFrom = state.packet;
    // Recover strip neighbors before the checkpoint without replaying cache updates.
    std::array<QoiPacket, radius> recent{ };
    auto cursor = state.stripStart;
    while (cursor.packet < state.packet) {
        auto &prior = recent[cursor.packet % radius];
        if (!readPacket(d.wire, cursor, pixels, prior))
            return fail("Packet unavailable");
        cursor = { prior.file.end, prior.pixels.end, prior.number + 1 };
    }
    for (;;) {
        if (state.packet % 512 == 0 && stop.stop_requested())
            return fail("Cancelled");
        QoiPacket p;
        if (!readPacket(d.wire, state, pixels, p))
            return fail("Packet unavailable");
        auto last = key == &QoiState::pixel ? p.pixels.end
                : key == &QoiState::file    ? p.file.end
                                            : p.number + 1;
        if (target < last) {
            apply(state, p, &step);
            auto count = std::min<Offset>(radius, p.number);
            for (auto i = p.number - count; i < p.number; ++i)
                step.neighbors.push_back(recent[i % radius]);
            step.neighbors.push_back(p);
            for (unsigned i = 0; i < radius; ++i) {
                QoiPacket next;
                if (!readPacket(d.wire, state, pixels, next))
                    break;
                step.neighbors.push_back(next);
                apply(state, next);
            }
            break;
        }
        recent[p.number % radius] = p;
        apply(state, p);
    }
    auto &p = step.packet;
    r.sequence = key == &QoiState::pixel ? target : p.pixels.begin;
    r.pixel.x = unsigned(r.sequence % d.width);
    r.pixel.y = unsigned(r.sequence / d.width);
    r.raster = r.sequence * channels + r.pixel.channel;
    r.fragments.push_back({ p.file.begin * 8, p.file.end * 8 });
    for (int i = 0; i < 25; ++i) {
        auto x = unsigned(int(r.pixel.x) + i % 5 - 2);
        auto y = unsigned(int(r.pixel.y) + i / 5 - 2);
        if (x >= d.width || y >= d.height)
            continue;
        auto at = Offset(y) * d.width + x;
        auto &cell = r.neighborhood[size_t(i)];
        cell.rgba = color(at);
        for (unsigned c = 0; c < channels; ++c)
            cell.channels[c] = sample(at, c);
        cell.sample = cell.channels[r.pixel.channel];
    }
    r.rgba = r.neighborhood[12].rgba;
    r.channels = r.neighborhood[12].channels;
    r.sample = r.channels[r.pixel.channel];
    if (!q.width || !q.height)
        return r;
    if (!q.step || q.width > 512 || q.height > 512
        || q.left + Offset(q.width - 1) * q.step >= d.width
        || q.top + Offset(q.height - 1) * q.step >= d.height)
        return fail("Invalid raster tile");
    auto &t = r.tile;
    t = { q.left, q.top, q.width, q.height, q.step, { } };
    t.data.resize(q.width * q.height * t.stride);
    for (unsigned y = 0; y < q.height; ++y) {
        if (stop.stop_requested())
            return fail("Cancelled");
        auto start = Offset(q.top + y * q.step) * d.width + q.left;
        for (unsigned x = 0; x < q.width; ++x) {
            auto cell = t.data.data() + (y * q.width + x) * t.stride;
            for (unsigned c = 0; c < 4; ++c)
                cell[c] = Byte(sample(start + x * q.step, c));
        }
    }
    return r;
}
} // namespace dacoviewer
