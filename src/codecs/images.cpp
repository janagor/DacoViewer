#include "inspect.h"
#include "pngdata.h"
#include <dacoexec/gif_decoder.hpp>
#include <dacoexec/png_decoder.hpp>
#include <dacoexec/qoi_decoder.hpp>
#include <dacoexec/tiff_decoder.hpp>

namespace dacoviewer {
namespace {
using namespace dacoexec;
using std::to_string;
constexpr size_t rasterCap = 16u << 20;
Offset rasterLimit(const Limits &limits)
{
    return std::min<Offset>(limits.output, rasterCap);
}
void describe(Analysis &a, image::layout layout)
{
    a.width = layout.width_;
    a.height = layout.height_;
    constexpr const char *names[] = { "Gray", "Gray + alpha", "RGB", "RGBA", "Indexed" };
    a.description += to_string(a.width) + " × " + to_string(a.height) + " · "
            + names[unsigned(layout.order_)] + " " + to_string(layout.depth_) + " bit";
}
void preview(Analysis &a, image::layout layout, Wire pixels,
             std::span<const image::rgba8> palette = { },
             std::optional<png::transparent_sample> key = { })
{
    auto measured = image::measure(layout);
    if (!measured.has_value() || measured.value_if()->extent_ > pixels.size())
        return;
    auto count = image::channels(layout.order_);
    auto bits = layout.depth_;
    auto stride = measured.value_if()->stride_;
    auto dimension = std::max(a.width, a.height);
    auto scale = [dimension](unsigned v) {
        return std::max(1u, v * std::min(dimension, 112u) / dimension);
    };
    a.thumbWidth = scale(a.width);
    a.thumbHeight = scale(a.height);
    a.thumbnail.resize(a.thumbWidth * a.thumbHeight * 4);
    for (unsigned y = 0; y < a.thumbHeight; ++y) {
        auto row = pixels.subspan((y * a.height / a.thumbHeight) * stride);
        for (unsigned x = 0; x < a.thumbWidth; ++x) {
            auto pos = x * a.width / a.thumbWidth;
            std::array<unsigned, 4> sample{ };
            std::array<uint8_t, 4> color{ 0, 0, 0, 255 };
            for (unsigned c = 0; c < count; ++c) {
                auto bit = (pos * count + c) * bits;
                unsigned n = std::to_integer<unsigned>(row[bit / 8]);
                if (bits < 8)
                    n = (n >> (8 - bits - bit % 8)) & ((1u << bits) - 1);
                if (bits == 16)
                    n = (n << 8) | std::to_integer<unsigned>(row[bit / 8 + 1]);
                sample[c] = n;
                color[c] = uint8_t(n * 255 / ((1u << bits) - 1));
            }
            if (layout.order_ == image::order::indexed) {
                if (sample[0] >= palette.size())
                    return;
                auto p = palette[sample[0]];
                color = { p.red_, p.green_, p.blue_, p.alpha_ };
            } else if (count <= 2) {
                color = { color[0], color[0], color[0], count == 2 ? color[1] : uint8_t(255) };
            }
            if (key && key->red_or_gray_ == sample[0]
                && (count == 1 || (key->green_ == sample[1] && key->blue_ == sample[2])))
                color[3] = 0;
            for (unsigned c = 0; c < 4; ++c)
                a.thumbnail[4 * (y * a.thumbWidth + x) + c] = Byte(color[c]);
        }
    }
}
template <class Decoder>
void raster(Source &source, Inspection &s, Decoder &decoder)
{
    drive(source, s.a, s.limits, s.stop, decoder,
          [&](auto input, bool final, auto page, unsigned work) {
              return decoder.step(input, final, page, work);
          });
}
void qoiImage(Source &source, Inspection &s)
{
    auto &a = s.a;
    qoi::limits caps{ { }, s.limits.input, rasterLimit(s.limits) };
    auto header = qoi::inspect(s.bytes);
    if (!s.check(header))
        return;
    auto layout = header.value_if()->layout_;
    a.description = "No checksum · ";
    describe(a, layout);
    s.field("QOI header", 0, 14);
    s.field("Colorspace", 13, 1, s.number(13, 1));
    size_t i = 14;
    Offset out = 0;
    constexpr const char *names[] = { "Index", "Diff", "Luma", "Run", "RGB", "RGBA" };
    auto extent = header.value_if()->pixel_bytes_;
    while (out < extent && i < s.bytes.size() && s.active()) {
        auto code = s.number(i, 1);
        unsigned type = unsigned(code >= 254 ? code - 250 : code >> 6);
        unsigned len = type >= 4 ? type : type == 2 ? 2 : 1;
        if (len > s.bytes.size() - i)
            break;
        auto next = out + image::channels(layout.order_) * (type == 3 ? 1 + code % 64 : 1);
        if (next > extent)
            break;
        if (s.field(names[type], i, len, code, 0, Kind::Packet)) {
            auto &n = a.nodes.back();
            n.output = { out, next };
            n.mapping = Mapping::Exact;
        }
        i += len;
        out = next;
    }
    if (out == extent && i < s.bytes.size()) {
        if (s.bytes.size() - i < 8)
            s.field("Partial end marker", i, s.bytes.size() - i);
        else if (s.number(i, 8, true) != 1)
            s.field("Invalid end marker", i, 8);
        else {
            s.field("End marker", i, 8);
            if (i + 8 < s.bytes.size())
                s.field("Trailing data", i + 8, s.bytes.size() - i - 8);
        }
    }
    if (!s.active())
        return;
    if (extent > caps.max_output_bytes_)
        return a.fail(Status::Limit, "QOI raster limit");
    qoi::decoder decoder;
    if (!s.check(decoder.reset(caps)))
        return;
    raster(source, s, decoder);
    a.verified = 0;
    if (a.status == Status::Complete)
        preview(a, layout, a.preview);
}
void pngImage(Source &source, Inspection &s, size_t previewCap)
{
    auto &a = s.a;
    png::limits caps{ { },   s.limits.input, rasterLimit(s.limits), s.limits.metadata,
                      65536, rasterCap };
    auto header = png::inspect(s.bytes);
    if (!s.check(header)) {
        if (a.status == Status::Integrity)
            a.diagnostic = "IHDR CRC32 failed · no trusted layout";
        return;
    }
    auto data = std::make_shared<PngData>();
    data->header = *header.value_if();
    describe(a, data->header.layout_);
    s.field("PNG signature", 0, 8);
    // Reserve the entire physical/logical map before allocating tree records.
    // Count only nonempty IDATs and size each vector once, including the
    // transient parents needed while attaching physical fragments.
    size_t segmentCount = 0;
    for (size_t at = 8; at + 12 <= s.bytes.size() && s.active();) {
        auto length = s.number(at, 4, true);
        if (length > s.bytes.size() - at - 12)
            break;
        if (length && s.number(at + 4, 4, true) == 0x49444154 && ++segmentCount > 65536)
            break;
        at += 12 + size_t(length);
    }
    constexpr size_t segmentCost = sizeof(Range) + 2 * sizeof(Offset);
    bool mapped =
            segmentCount <= 65536 && segmentCount <= a.remainingMetadata(s.limits) / segmentCost;
    if (mapped) {
        a.extraMetadata += segmentCount * segmentCost;
        data->segments.reserve(segmentCount);
        data->parents.reserve(segmentCount);
        data->starts.reserve(segmentCount);
    }
    Offset parent = 0;
    for (size_t at = 8; at + 12 <= s.bytes.size() && s.active();) {
        auto length = s.number(at, 4, true);
        if (length > s.bytes.size() - at - 12)
            break;
        std::string type(reinterpret_cast<const char *>(s.bytes.data() + at + 4), 4);
        if (!std::ranges::all_of(
                    type, [](char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'); }))
            break;
        auto id = s.field(type, at, 12 + length, length, 0, Kind::Scope);
        s.field("CRC32", at + 8 + length, 4, s.number(at + 8 + size_t(length), 4, true), id,
                Kind::Integrity);
        auto body = at + 8;
        if (type == "PLTE")
            data->plte = body;
        if (type == "PLTE" && length <= 768 && length % 3 == 0) {
            for (size_t i = 0; i < length; i += 3)
                s.field("Palette RGB " + to_string(i / 3), body + i, 3, s.number(body + i, 3, true),
                        id);
        }
        if (type == "tRNS") {
            data->alpha = body;
            data->alphaCount = length;
            auto color = s.number(25, 1);
            if (color == 3 && length <= 256) {
                for (size_t i = 0; i < length; ++i)
                    s.field("Palette alpha " + to_string(i), body + i, 1, s.number(body + i, 1),
                            id);
            } else if (color == 0 && length == 2) {
                s.field("Transparent gray", body, 2, s.number(body, 2, true), id);
            } else if (color == 2 && length == 6) {
                constexpr const char *names[] = { "Transparent red", "Transparent green",
                                                  "Transparent blue" };
                for (unsigned channel = 0; channel < 3; ++channel)
                    s.field(names[channel], body + channel * 2, 2,
                            s.number(body + channel * 2, 2, true), id);
            }
        }
        if (type == "IDAT")
            ++data->summary.chunks;
        if (type == "IDAT" && length) {
            if (!parent)
                parent = id;
            if (mapped) {
                data->segments.push_back({ at + 8, at + 8 + length });
                data->parents.push_back(id);
            }
        }
        if (type == "IHDR" && length == 13) {
            s.field("Width", at + 8, 4, s.number(at + 8, 4, true), id);
            s.field("Height", at + 12, 4, s.number(at + 12, 4, true), id);
            s.field("Adam7", at + 20, 1, s.number(at + 20, 1), id);
        }
        at += 12 + size_t(length);
    }
    if (!s.active())
        return;
    if (header.value_if()->pixel_bytes_ > caps.max_output_bytes_
        || header.value_if()->workspace_bytes_ > caps.max_workspace_bytes_)
        return a.fail(Status::Limit,
                      "PNG raster or workspace limit · inspect chunks and file bytes only");
    auto decoder = std::make_unique<png::decoder>();
    Bytes scratch(header.value_if()->workspace_bytes_);
    if (!s.check(decoder->reset(caps, scratch)))
        return;
    raster(source, s, *decoder);
    if (a.status != Status::Complete) {
        if (a.status == Status::Integrity) {
            bool crc = !decoder->zlib_error();
            a.diagnostic = crc ? "Chunk CRC32 failed" : "IDAT Adler-32 failed";
        }
        if (a.delivered)
            a.diagnostic += " · provisional raster bytes";
        return;
    }
    preview(a, data->header.layout_, a.preview, decoder->palette(), decoder->transparency_key());
    if (!mapped) {
        a.description +=
                " · IDAT segment map exceeds metadata budget · pixel navigation unavailable";
        return;
    }
    data->palette.assign(decoder->palette().begin(), decoder->palette().end());
    data->key = decoder->transparency_key();
    decoder.reset();
    Bytes().swap(scratch);
    data->wire = std::move(s.bytes);
    a.pngData = data;
    s.nested(Format::Zlib, data->segments, parent, false);
    std::vector<Offset>().swap(data->parents);
    if (!data->raster.empty()) {
        auto count = std::min(data->raster.size(), previewCap);
        a.preview.assign(data->raster.data(), data->raster.data() + count);
    }
    if (!a.png)
        a.pngData.reset();
}
void gifFields(Inspection &s, size_t at, size_t end, Offset id)
{
    while (at < end && s.active()) {
        auto marker = s.number(at, 1);
        if (marker == 0x3b) {
            s.field("Trailer", at, 1);
            return;
        }
        if (marker == 0x21 && at + 2 <= end) {
            auto label = s.number(at + 1, 1);
            s.field(label == 0xf9 ? "Graphic control" : "Extension", at, 2, label, id);
            at += 2;
        } else if (marker == 0x2c && at + 10 <= end) {
            auto flags = s.number(at + 9, 1);
            s.field("Image descriptor", at, 10, flags, id);
            at += 10;
            if (flags & 128) {
                auto bytes = 6u << (flags & 7);
                s.field("Local palette", at, bytes, bytes / 3, id);
                at += bytes;
            }
            if (at >= end)
                return;
            s.field("Minimum LZW code size", at, 1, s.number(at, 1), id);
            ++at;
        } else
            return;
        while (at < end && s.active()) {
            auto n = size_t(s.number(at, 1));
            if (n >= end - at)
                return;
            s.field("Data sub-block", at, n + 1, n, id);
            at += n + 1;
            if (!n)
                break;
        }
    }
}
void gifImage(Inspection &s)
{
    auto &a = s.a;
    gif::limits caps{
        { }, s.limits.input, s.limits.output, s.limits.metadata, 2 * rasterCap, 10000
    };
    auto header = gif::inspect(s.bytes);
    if (!s.check(header))
        return;
    auto screen = *header.value_if();
    s.field("Logical screen", 0, 13);
    s.field("Global palette", 13, screen.palette_size_ * 3u, screen.palette_size_);
    image::layout layout{ screen.width_, screen.height_, image::order::rgba };
    describe(a, layout);
    Offset previousEnd = 13 + screen.palette_size_ * 3u;
    if (screen.canvas_bytes_ > rasterCap || screen.canvas_bytes_ > caps.max_output_bytes_) {
        gifFields(s, size_t(previousEnd), s.bytes.size(), 0);
        if (s.active())
            a.fail(Status::Limit, "GIF canvas limit");
        return;
    }
    auto decoder = std::make_unique<gif::decoder>();
    Bytes canvas(screen.canvas_bytes_), previous(canvas.size()), output(65536);
    if (!s.check(decoder->reset(caps, canvas, previous)))
        return;
    auto pending = Wire(s.bytes);
    unsigned ordinal = 0;
    while (s.active()) {
        auto result = decoder->step(pending, true, output, s.limits.quota);
        auto p = decoder->progress();
        recordProgress(a, p);
        pending = pending.subspan(p.consumed_);
        if (!s.check(result))
            return;
        if (*result.value_if() == gif::status::done) {
            s.field("Trailer", a.size - 1, 1);
            if (!a.unit)
                return a.fail(Status::Invalid, "Frame unavailable");
            a.status = Status::Complete;
            return;
        }
        if (*result.value_if() != gif::status::frame)
            continue;
        ++ordinal;
        auto f = decoder->current();
        auto &control = f.control_;
        auto description = to_string(f.width_) + " × " + to_string(f.height_) + " at "
                + to_string(f.left_) + "," + to_string(f.top_) + " · "
                + to_string(control.delay_cs_ * 10u) + " ms · disposal "
                + to_string(unsigned(control.disposal_)) + (f.interlaced_ ? " · interlaced" : "")
                + (f.local_ ? " · local palette" : "")
                + (control.transparent_ ? " · transparent " + to_string(*control.transparent_)
                                        : "");
        auto id = s.field("Frame " + to_string(ordinal), previousEnd, p.input_bytes_ - previousEnd,
                          ordinal, 0, Kind::Unit, description);
        gifFields(s, size_t(previousEnd), size_t(p.input_bytes_), id);
        previousEnd = p.input_bytes_;
        if (ordinal == std::max(1u, s.limits.unit)) {
            a.unit = ordinal;
            a.description = "Frame " + to_string(ordinal) + " · " + a.description;
            preview(a, layout, canvas);
            s.publish(canvas);
        }
    }
}
void tiffTag(Inspection &s, Offset page, Offset at, size_t width, bool big)
{
    auto key = s.number(at, 2, big), type = s.number(at + 2, 2, big),
         count = s.number(at + 4, width, big);
    auto name = key == 256 ? "Width"
            : key == 257   ? "Height"
            : key == 273   ? "Strip offsets"
            : key == 279   ? "Strip byte counts"
            : key == 324   ? "Tile offsets"
            : key == 325   ? "Tile byte counts"
            : key == 317   ? "Predictor"
            : key == 259   ? "Compression"
                           : "Tag";
    std::string label = std::string(name) + " " + to_string(key);
    constexpr unsigned widths[] = { 0, 1, 1, 2, 4, 8, 1, 1, 2, 4, 8, 4, 8, 4, 0, 0, 8, 8, 8 };
    if (type >= std::size(widths) || !widths[type] || !count)
        return;
    auto size = widths[type];
    auto field = at + 4 + width;
    bool indirect = count > width / size;
    auto start = indirect ? s.number(field, width, big) : field;
    if (start > s.a.size || count > (s.a.size - start) / size)
        return;
    auto id = s.field(label, at, 4 + 2 * width, s.number(start, size, big), page, Kind::Scope,
                      "Type " + to_string(type) + " · " + to_string(count)
                              + (indirect ? " indirect" : " inline") + " values");
    if (!id)
        return;
    s.field("Type", at + 2, 2, type, id);
    s.field("Count", at + 4, width, count, id);
    if (indirect)
        s.field("Value offset", field, width, start, id);
    for (Offset i = 0; i < count && s.active(); ++i) {
        auto pos = start + i * size;
        if (!s.field(label + " [" + to_string(i) + "]", pos, size, s.number(pos, size, big), id)) {
            s.a.omit(0, count - i - 1);
            break;
        }
    }
}
void tiffImage(Inspection &s)
{
    auto &a = s.a;
    auto index = std::make_unique<tiff::index>();
    tiff::limits caps{ { },
                       std::max(a.size, s.limits.input),
                       rasterLimit(s.limits),
                       s.limits.metadata,
                       rasterLimit(s.limits),
                       rasterCap };
    // The index computes sizes without allocating a raster. Apply the
    // display budget only to the page the user asks us to decode.
    auto indexCaps = caps;
    indexCaps.max_output_bytes_ = UINT64_MAX;
    indexCaps.max_expanded_bytes_ = UINT64_MAX;
    indexCaps.max_workspace_bytes_ = SIZE_MAX;
    if (!s.check(index->reset(a.size, indexCaps)))
        return;
    bool big = s.number(0, 1) == 'M';
    bool wide = s.number(2, 2, big) == 43;
    size_t width = wide ? 8 : 4, countSize = wide ? 8 : 2, tagSize = wide ? 20 : 12;
    auto at = s.number(width, width, big);
    s.field(wide ? "BigTIFF" : "TIFF", 0, width * 2, width * 8, 0, Kind::Scope,
            big ? "Big endian" : "Little endian");
    std::optional<tiff::page> selected;
    while (s.active()) {
        auto next = index->step(*s.ranges, s.limits.quota);
        if (!s.check(next))
            return;
        if (*next.value_if() == tiff::index_status::done)
            break;
        if (*next.value_if() != tiff::index_status::page)
            continue;
        auto page = index->current();
        auto ordinal = page.index() + 1;
        auto &spec = page.info();
        auto count = s.number(at, countSize, big);
        auto id = s.field("Page " + to_string(ordinal), at, countSize + tagSize * count + width,
                          ordinal, 0, Kind::Unit,
                          to_string(page.blocks()) + (spec.tile_width_ ? " tiles" : " strips")
                                  + (spec.planar_ ? " · separate" : " · chunky") + " · compression "
                                  + to_string(unsigned(spec.compression_))
                                  + (spec.predictor_ ? " · predictor" : ""));
        at += countSize;
        for (Offset i = 0; i < count && s.active(); ++i, at += tagSize) {
            tiffTag(s, id, at, width, big);
        }
        at = s.number(at, width, big);
        if (ordinal == std::max(1u, s.limits.unit))
            selected = page;
    }
    if (!s.active())
        return;
    if (!selected)
        return a.fail(Status::Invalid, "Page unavailable");
    a.unit = selected->index() + 1;
    auto method = selected->info().compression_;
    bool checked = method == tiff::compression::deflate || method == tiff::compression::old_deflate;
    a.description = "Page " + to_string(a.unit)
            + (checked ? " · DEFLATE band checks only · " : " · No payload checksum · ");
    describe(a, selected->info().layout_);
    if (selected->pixel_bytes() > caps.max_output_bytes_)
        return a.fail(Status::Limit, "TIFF raster limit");
    if (selected->workspace_size() > caps.max_workspace_bytes_)
        return a.fail(Status::Limit, "TIFF workspace limit");
    auto decoder = std::make_unique<tiff::decoder>();
    Bytes scratch(selected->workspace_size());
    if (!s.check(decoder->reset(*selected, caps, scratch)))
        return;
    s.selected(*decoder);
    if (a.status == Status::Complete)
        preview(a, selected->info().layout_, a.preview);
}
} // namespace
void inspectImage(Source &source, Analysis &a, const Limits &limits, StopToken stop)
{
    auto budget = limits;
    // The temporary full raster is bounded separately. Nested traces
    // charge their filtered bytes to the remaining analysis work budget.
    if (a.format != Format::Gif)
        budget.preview = size_t(rasterLimit(limits));
    Inspection s{ a, budget, stop };
    if (!s.load(source))
        return;
    switch (a.format) {
    case Format::Png:
        pngImage(source, s, limits.preview);
        break;
    case Format::Gif:
        gifImage(s);
        break;
    case Format::Qoi:
        qoiImage(source, s);
        break;
    default:
        tiffImage(s);
    }
    if (a.preview.size() > limits.preview) {
        a.preview.resize(limits.preview);
        a.preview.shrink_to_fit();
    }
}
} // namespace dacoviewer
