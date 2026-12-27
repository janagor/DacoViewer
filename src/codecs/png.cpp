#include "pngdata.h"
#include <cmath>

namespace dacoviewer {
namespace {
using std::to_string;
unsigned octet(const Bytes &v, Offset at)
{
    return std::to_integer<unsigned>(v[size_t(at)]);
}
struct Inputs
{
    unsigned l, u, c;
    unsigned predict(unsigned mode) const
    {
        switch (mode) {
        case 0:
            return 0;
        case 1:
            return l;
        case 2:
            return u;
        case 3:
            return (l + u) / 2;
        default: {
            auto p = int(l + u) - int(c);
            auto dl = std::abs(p - int(l)), du = std::abs(p - int(u)), dc = std::abs(p - int(c));
            return dl <= du && dl <= dc ? l : du <= dc ? u : c;
        }
        }
    }
};
Inputs inputs(const PngData &d, const PngPass &p, Offset at)
{
    auto bpp = (d.summary.channels * d.summary.depth + 7) / 8;
    bool left = (at - p.start) % p.stride > bpp;
    bool above = at >= p.start + p.stride;
    return { left ? octet(d.rows, at - bpp) : 0, above ? octet(d.rows, at - p.stride) : 0,
             above && left ? octet(d.rows, at - bpp - p.stride) : 0 };
}
unsigned sample(const Bytes &bytes, Offset start, unsigned index, unsigned depth)
{
    auto bit = index * depth;
    unsigned v = octet(bytes, start + bit / 8);
    if (depth == 16)
        return v * 256 + octet(bytes, start + bit / 8 + 1);
    return (v >> (8 - depth - bit % 8)) & ((1u << depth) - 1);
}
unsigned rgba(const PngData &d, Pixel px, std::array<unsigned, 4> *stored = nullptr,
              std::string *description = nullptr)
{
    auto &s = d.summary;
    std::array<unsigned, 4> samples{ }, colors{ 0, 0, 0, 255 };
    for (unsigned i = 0; i < s.channels; ++i) {
        auto v = sample(d.raster, px.y * d.header.row_bytes_, px.x * s.channels + i, s.depth);
        samples[i] = v;
        colors[i] = v * 255 / ((1u << s.depth) - 1);
    }
    if (stored)
        *stored = samples;
    if (s.indexed) {
        auto value = samples[0];
        auto c = d.palette[value];
        if (description) {
            *description = "PLTE[" + to_string(value) + "] @ file " + to_string(d.plte + 3 * value)
                    + " → RGB " + to_string(c.red_) + ", " + to_string(c.green_) + ", "
                    + to_string(c.blue_)
                    + (value < d.alphaCount ? " · tRNS @ " + to_string(d.alpha + value) + " = "
                                       + to_string(c.alpha_)
                                            : " · opaque");
        }
        return (unsigned(c.red_) << 24) | (unsigned(c.green_) << 16) | (unsigned(c.blue_) << 8)
                | c.alpha_;
    }
    if (s.channels <= 2) {
        colors[3] = s.channels == 2 ? colors[1] : 255;
        colors[1] = colors[2] = colors[0];
    }
    if (d.key) {
        auto k = *d.key;
        bool match = samples[0] == k.red_or_gray_
                && (s.channels == 1 || (samples[1] == k.green_ && samples[2] == k.blue_));
        if (match)
            colors[3] = 0;
        if (description) {
            *description =
                    "tRNS key @ file " + to_string(d.alpha) + " · " + to_string(k.red_or_gray_);
            if (s.channels == 3)
                *description += ", " + to_string(k.green_) + ", " + to_string(k.blue_);
            *description += match ? " matches → transparent" : " differs → opaque";
        }
    }
    return (colors[0] << 24) | (colors[1] << 16) | (colors[2] << 8) | colors[3];
}
} // namespace
bool PngData::reconstruct(StopToken stop)
{
    if (rows.size() != header.filtered_bytes_ || raster.size() != header.pixel_bytes_)
        return false;
    auto &s = summary;
    s.channels = dacoexec::image::channels(header.layout_.order_);
    s.depth = header.layout_.depth_;
    s.indexed = header.layout_.order_ == dacoexec::image::order::indexed;
    s.adam = header.interlaced_;
    s.raster = raster.size();
    s.filtered = rows.size();
    s.tokens = trace.totals.tokens;
    s.blocks = trace.totals.blocks;
    s.types = trace.totals.types;
    constexpr unsigned geometry[][4] = { { 0, 0, 8, 8 }, { 4, 0, 8, 8 }, { 0, 4, 4, 8 },
                                         { 2, 0, 4, 4 }, { 0, 2, 2, 4 }, { 1, 0, 2, 2 },
                                         { 0, 1, 1, 2 }, { 0, 0, 1, 1 } };
    Offset at = 0;
    for (unsigned i = s.adam ? 0 : 7; i < (s.adam ? 7u : 8u); ++i) {
        auto [x, y, dx, dy] = geometry[i];
        if (x >= header.layout_.width_ || y >= header.layout_.height_)
            continue;
        auto w = (header.layout_.width_ - x + dx - 1) / dx,
             h = (header.layout_.height_ - y + dy - 1) / dy;
        auto stride = 1 + (w * s.depth * s.channels + 7) / 8;
        PngPass p{ i + 1, x, y, dx, dy, w, h, at, stride, s.rows };
        if (p.end() > rows.size())
            return false;
        passes.push_back(p);
        s.rows += h;
        for (unsigned j = 0; j < h; ++j, at += stride) {
            auto mode = octet(rows, at);
            if (mode >= 5)
                return false;
            ++s.filters[mode];
            // Reuse inflated storage for reconstructed pass bytes, including
            // unused packed bits. Subtraction recovers the exact residual.
            for (auto k = at + 1; k < at + stride; ++k) {
                if (!(k % 4096) && stop.stop_requested())
                    return false;
                rows[k] = Byte((octet(rows, k) + inputs(*this, p, k).predict(mode)) & 255);
            }
            auto start = (y + j * dy) * header.row_bytes_;
            for (unsigned k = 0; k < w; ++k) {
                if (!(k % 4096) && stop.stop_requested())
                    return false;
                for (unsigned c = 0; c < s.channels; ++c)
                    if (sample(rows, at + 1, k * s.channels + c, s.depth)
                        != sample(raster, start, (x + k * dx) * s.channels + c, s.depth))
                        return false;
            }
        }
    }
    return at == rows.size();
}
const PngPass &PngData::pass(Pixel p) const
{
    return *std::ranges::find_if(passes, [p](const PngPass &g) {
        return p.x >= g.x && p.y >= g.y && (p.x - g.x) % g.dx == 0 && (p.y - g.y) % g.dy == 0;
    });
}
const PngPass &PngData::scan(Offset at) const
{
    return *std::ranges::find_if(passes, [at](const PngPass &p) { return at < p.end(); });
}
Pixel PngData::reverse(Offset at) const
{
    const auto &p = scan(at);
    auto k = unsigned((at - p.start) % p.stride);
    unsigned bit = k ? 8 * (k - 1) : 0, i = bit / summary.depth;
    return { p.x + p.dx * (i / summary.channels), p.y + p.dy * unsigned((at - p.start) / p.stride),
             i % summary.channels, (bit % summary.depth) / 8 };
}
unsigned PngData::residual(Offset at) const
{
    const auto &p = scan(at);
    auto marker = at - (at - p.start) % p.stride;
    if (at == marker)
        return octet(rows, at);
    return (octet(rows, at) - inputs(*this, p, at).predict(octet(rows, marker))) & 255;
}
namespace {
void drawTile(const PngData &d, const PngQuery &q, PngReply &r, StopToken stop)
{
    auto &t = r.tile;
    auto &s = d.summary;
    auto &l = d.header.layout_;
    if (!q.step || q.step > 1u << 20 || q.left >= l.width_ || q.top >= l.height_)
        return;
    t = { q.left, q.top, std::min(q.width, 2048u), std::min(q.height, 2048u), q.step, { } };
    t.width = std::min(t.width, (l.width_ - t.left + t.step - 1) / t.step);
    t.height = std::min(t.height, (l.height_ - t.top + t.step - 1) / t.step);
    if (t.width)
        t.height = std::min(t.height, 512u * 512 / t.width);
    t.data.reserve(t.width * t.height * t.stride);
    const auto pixelBytes = (s.channels * s.depth + 7) / 8;
    const auto byteInPixel = r.pixel.channel * s.depth / 8 + r.pixel.byte;
    const auto channelBytes = s.depth == 16 ? 2u : 1u;
    const auto output = r.token.output;
    for (unsigned y = 0; y < t.height; ++y) {
        if (stop.stop_requested())
            return;
        for (unsigned x = 0; x < t.width; ++x) {
            Pixel px{ t.left + x * t.step, t.top + y * t.step, r.pixel.channel, r.pixel.byte };
            auto color = rgba(d, px);
            auto &p = d.pass(px);
            auto at = p.offset(px, s.depth, s.channels);
            for (unsigned shift : { 24u, 16u, 8u, 0u })
                t.data.push_back(Byte((color >> shift) & 255));
            auto first = at - byteInPixel;
            auto marker = first - (first - p.start) % p.stride;
            auto filter = octet(d.rows, marker);
            for (unsigned c = 0; c < 4; ++c) {
                unsigned residual = 0;
                if (c < s.channels) {
                    auto k = first + c * channelBytes + r.pixel.byte;
                    residual = (octet(d.rows, k) - inputs(d, p, k).predict(filter)) & 255;
                }
                t.data.push_back(Byte(residual));
            }
            t.data.push_back(Byte(p.id));
            auto coverage = first < output.end && output.begin < first + pixelBytes
                    ? PngTile::pixelCovered
                    : 0u;
            if (output.contains(at))
                coverage |= PngTile::residualCovered;
            t.data.push_back(Byte(coverage));
        }
    }
}
void describeToken(const PngData &d, const PngTrace &trace, PngReply &r)
{
    auto &t = r.token;
    auto block = std::ranges::find(trace.blocks, t.block, &Block::number);
    if (block == trace.blocks.end())
        return;
    auto index = size_t(block - trace.blocks.begin());
    auto &table = trace.tables[index];
    r.construction = table.construction;
    r.widths = table.widths;
    if (block->type == 1) {
        for (unsigned i = 0; i < 288; ++i)
            r.widths[1].push_back(i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8);
        r.widths[2].resize(32, 5);
    }
    for (size_t i = index > 12 ? index - 12 : 0; i < trace.blocks.size() && i <= index + 12; ++i) {
        // Only a closing event establishes the final span. Even an empty
        // DEFLATE block consumes bits, unlike a retained opening record.
        if (trace.blocks[i].bits.length())
            r.blocks.push_back(trace.blocks[i]);
    }
    // A block can span millions of bits. Read only the header, selected
    // instruction, end code and final alignment, in transmission order.
    auto readBits = [&](Range bits, std::vector<Range> &fragments, std::string &text,
                        std::vector<Range> *chunks = nullptr) {
        fragments = d.fragments(bits, chunks);
        for (auto part : fragments)
            for (auto bit = part.begin; bit < part.end; ++bit)
                text += char('0' + ((octet(d.wire, bit / 8) >> (bit % 8)) & 1));
    };
    auto field = [&](BitField &f, Offset start, Offset end) {
        f.begin = start;
        if (start < end && end - start <= 48)
            readBits({ start, end }, f.fragments, f.bits);
    };
    auto start = block->bits.begin, end = block->bits.end;
    field(r.header, start, block->type ? start + 3 : ((start + 10) / 8) * 8 + 32);
    if (r.widths[1].size() > 256)
        field(r.eob, end - r.widths[1][256], end);
    if (block->number == d.summary.blocks)
        field(r.paddingBits, end, (d.summary.zlib - 4) * 8);
    if (!t.number)
        return;
    index = size_t(t.number - trace.tokens.front().number);
    for (size_t i = index > 12 ? index - 12 : 0; i < trace.tokens.size() && i <= index + 12; ++i)
        r.tokens.push_back(trace.tokens[i]);
    auto bits = t.bits;
    if (block->type == 0) {
        bits.begin += 8 * (r.filtered - t.output.begin);
        bits.end = bits.begin + 8;
    }
    readBits(bits, r.fragments, r.ribbon, &r.chunks);
    if (t.distance) {
        auto at = r.filtered - t.distance;
        r.copied = d.reverse(at);
        auto &p = d.scan(at);
        r.copiedMarker = (at - p.start) % p.stride == 0;
    }
    r.historyStart = r.filtered > 32768 ? r.filtered - 32768 : 0;
    for (auto k = r.historyStart; k < r.filtered; ++k)
        r.history.push_back(Byte(d.residual(k)));
}
} // namespace
PngReply explainPng(PngData &d, const PngQuery &q, StopToken stop)
{
    PngReply r;
    r.generation = q.generation;
    r.run = q.run;
    r.request = q.request;
    auto &s = d.summary;
    auto &layout = d.header.layout_;
    auto &px = r.pixel;
    px = q.pixel;
    auto failure = [&](std::string text) {
        r.error = std::move(text);
        return std::move(r);
    };
    if (q.locate > Locate::Hover)
        return failure("Unknown PNG request");
    if (px.x >= layout.width_ || px.y >= layout.height_ || px.channel >= s.channels
        || px.byte > (s.depth == 16 ? 1u : 0u))
        return failure("Outside raster");
    Offset at = q.at;
    auto by = q.locate;
    if (by == Locate::Sequence) {
        if (at >= Offset(layout.width_) * layout.height_)
            return failure("Outside pixel sequence");
        for (auto &g : d.passes) {
            if (at < Offset(g.width) * g.height) {
                px.x = g.x + unsigned(at % g.width) * g.dx;
                px.y = g.y + unsigned(at / g.width) * g.dy;
                break;
            }
            at -= Offset(g.width) * g.height;
        }
        by = Locate::Pixel;
    } else if (by == Locate::Row) {
        if (at >= s.rows)
            return failure("Outside scanlines");
        for (auto &p : d.passes)
            if (at >= p.row && at < p.row + p.height) {
                at = p.start + (at - p.row) * p.stride;
                break;
            }
        by = Locate::Filtered;
    } else if (by == Locate::Raster) {
        if (at >= s.raster)
            return failure("Outside raster");
        auto bit = unsigned(at % d.header.row_bytes_) * 8;
        px = { bit / s.depth / s.channels, unsigned(at / d.header.row_bytes_),
               bit / s.depth % s.channels, bit % s.depth / 8 };
        by = Locate::Pixel;
    } else if (by == Locate::FileBit) {
        auto body = std::ranges::lower_bound(d.segments, at / 8 + 1, { }, &Range::end);
        if (body == d.segments.end() || !body->contains(at / 8))
            return failure("Outside IDAT payload");
        at = at - body->begin * 8 + d.starts[size_t(body - d.segments.begin())];
    }
    if (by == Locate::Pixel || by == Locate::Hover)
        at = d.pass(px).offset(px, s.depth, s.channels);
    if (by != Locate::Token && by != Locate::Block && by != Locate::FileBit && at >= s.filtered)
        return failure("Outside scanlines");
    auto *trace = &d.trace;
    auto *token = trace->find(by, at);
    auto hasBlock = [&] {
        return by == Locate::Block
                && std::ranges::find(trace->blocks, at, &Block::number) != trace->blocks.end();
    };
    // The final block closes before its byte-alignment padding arrives.
    // A known range alone doesn't guarantee complete construction details.
    auto selectedBlock = token ? token->block : by == Locate::Block ? at : 0;
    bool incompleteBlock = !trace->blocks.empty() && trace->blocks.back().number == selectedBlock
            && (!trace->blocks.back().bits.length() || trace->omittedPadding);
    // A retained instruction can be in a complete block yet the next
    // byte of the same pixel can lie beyond the retained token prefix.
    auto pixelBytes = (s.channels * s.depth + 7) / 8;
    bool nearEnd = token && trace->tokens.back().output.end < s.filtered
            && token->output.end + pixelBytes - 1 > trace->tokens.back().output.end;
    if (by != Locate::Hover && !trace->complete && s.tokens
        && ((!token && !hasBlock()) || incompleteBlock || nearEnd)) {
        // A byte-targeted replay can start in the middle of a block. Only
        // a replay aimed at this block retained its beginning. Reuse that
        // exact window across tiles, including blocks without any tokens.
        bool cached = d.replay
                && (by == Locate::Block ? d.replay->target == Locate::Block && d.replay->at == at
                                    && d.replay->found
                                        : d.replay->find(by, at) != nullptr);
        if (!cached) {
            auto replay = std::make_unique<PngTrace>();
            replay->replay = true;
            replay->target = by;
            replay->at = at;
            Limits limits;
            limits.output = s.filtered;
            limits.records = 0;
            limits.preview = 0;
            limits.pngTrace = replay.get();
            IdatSource source(d);
            if (analyze(source, Format::Zlib, limits, stop).status != Status::Complete)
                return failure("Replay interrupted");
            d.replay = std::move(replay);
            r.replayed = 1;
        }
        trace = d.replay.get();
        token = trace->find(by, at);
    }
    if (token)
        r.token = *token;
    if (by == Locate::Token || by == Locate::Block || by == Locate::FileBit) {
        if (!token) {
            if (!hasBlock())
                return failure("No output instruction · mapping unavailable");
            r.token.block = at;
            describeToken(d, *trace, r);
            drawTile(d, q, r, stop);
            return r;
        }
        if (!token->output.length())
            return failure("Empty stored extent · no output");
        auto bit = at;
        at = token->output.begin;
        if (by == Locate::FileBit && !token->code.length() && !token->distance)
            at += (bit - token->bits.begin) / 8;
        by = Locate::Filtered;
    }
    if (by == Locate::Filtered)
        px = d.reverse(at);
    const auto &p = d.pass(px);
    r.pass = p.id;
    r.col = (px.x - p.x) / p.dx;
    r.line = (px.y - p.y) / p.dy;
    r.sequence = Offset(r.line) * p.width + r.col;
    for (auto &prior : d.passes) {
        if (prior.id == p.id)
            break;
        r.sequence += Offset(prior.width) * prior.height;
    }
    r.row = p.row + r.line;
    r.dx = p.dx;
    r.dy = p.dy;
    r.distance = (s.channels * s.depth + 7) / 8;
    r.marker = p.start + r.line * p.stride;
    r.isMarker = at == r.marker;
    r.filtered = at;
    r.filter = octet(d.rows, r.marker);
    if (r.isMarker) {
        // A marker belongs to a pass row, never to its first sample. Keep
        // the pass origin for the overlay and the current residual plane.
        px.channel = q.pixel.channel;
        px.byte = q.pixel.byte;
    } else {
        r.raster = px.y * d.header.row_bytes_ + (px.x * s.channels + px.channel) * s.depth / 8
                + px.byte;
        r.shift = s.depth < 8 ? 8 - s.depth - (r.col * s.depth) % 8 : 0;
        r.padding = unsigned((p.stride - 1) * 8 - p.width * s.channels * s.depth);
        auto v = inputs(d, p, at);
        r.left = v.l;
        r.above = v.u;
        r.corner = v.c;
        r.prediction = v.predict(r.filter);
        r.residual = d.residual(at);
        r.result = octet(d.rows, at);
        r.rgba = rgba(d, px, &r.channels, &r.colors);
        r.sample = r.channels[px.channel];
    }
    if (q.locate == Locate::Hover)
        return r;
    if (token)
        describeToken(d, *trace, r);
    for (auto i = r.marker + 1; i < r.marker + p.stride; ++i) {
        if (i % 4096 == 0 && stop.stop_requested())
            return failure("Cancelled");
        auto neighbors = inputs(d, p, i);
        for (unsigned mode = 0; mode < 5; ++mode) {
            auto byte = (octet(d.rows, i) - neighbors.predict(mode)) & 255;
            r.scores[mode] += std::min(byte, 256 - byte);
        }
    }
    r.adaptive = unsigned(std::ranges::min_element(r.scores) - r.scores.begin());
    if (!r.isMarker) {
        auto begin = p.offset({ px.x, px.y }, s.depth, s.channels);
        for (auto k = begin; k < begin + r.distance; ++k) {
            auto prediction = inputs(d, p, k).predict(r.filter);
            auto result = octet(d.rows, k);
            PixelByte b{ k, prediction, (result - prediction) & 255, result, { } };
            if (trace->replay) {
                for (auto &item : trace->adjacent)
                    if (item.output.contains(k)) {
                        b.producer = item;
                        break;
                    }
            } else if (auto *item = trace->find(Locate::Filtered, k))
                b.producer = *item;
            r.pixelBytes.push_back(b);
        }
        for (unsigned i = 0; i < r.neighborhood.size(); ++i) {
            Pixel cell{ px.x + i % 5 - 2, px.y + i / 5 - 2, px.channel };
            if (cell.x < layout.width_ && cell.y < layout.height_) {
                auto &n = r.neighborhood[i];
                n.rgba = rgba(d, cell, &n.channels);
                n.sample = n.channels[cell.channel];
            }
        }
    }
    auto first = q.scanFrom < s.filtered ? q.scanFrom : at > 32 ? at - 32 : 0;
    for (Offset i = first; i < std::min(s.filtered, first + 96); ++i) {
        auto &g = d.scan(i);
        auto coord = d.reverse(i);
        r.scan.push_back({ i, g.row + (i - g.start) / g.stride, d.residual(i), coord.channel,
                           coord.byte, (i - g.start) % g.stride == 0, g.id,
                           unsigned((i - g.start) / g.stride) });
    }
    if (r.isMarker)
        r.intervals.push_back({ r.marker, r.marker + p.stride });
    else if (q.groupWidth > 1 || q.groupHeight > 1) {
        for (auto &g : d.passes) {
            auto xEnd = std::min(layout.width_, px.x + std::min(64u, q.groupWidth));
            auto yEnd = std::min(layout.height_, px.y + std::min(64u, q.groupHeight));
            auto x = g.x;
            if (x < px.x)
                x += ((px.x - x + g.dx - 1) / g.dx) * g.dx;
            if (x >= xEnd)
                continue;
            for (unsigned y = px.y; y < yEnd; ++y)
                if (y >= g.y && (y - g.y) % g.dy == 0) {
                    auto last = x + ((xEnd - 1 - x) / g.dx) * g.dx;
                    r.intervals.push_back(
                            { g.offset({ x, y }, s.depth, s.channels),
                              g.offset({ last, y, s.channels - 1, unsigned(s.depth == 16) },
                                       s.depth, s.channels)
                                      + 1 });
                }
        }
    } else
        r.intervals.push_back({ r.pixelBytes.front().at, r.pixelBytes.back().at + 1 });
    drawTile(d, q, r, stop);
    return r;
}
} // namespace dacoviewer
