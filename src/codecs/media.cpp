#include "inspect.h"
#include <dacoexec/flac_decoder.hpp>
#include <dacoexec/seven_zip_decoder.hpp>
#include <limits>
namespace dacoviewer {
using namespace dacoexec;
using std::to_string;
namespace {
struct Peak
{
    int low = INT32_MAX, high = INT32_MIN;
    void include(int value)
    {
        low = std::min(low, value);
        high = std::max(high, value);
    }
};
// Accumulate a fixed number of extrema, merging adjacent bins when a
// stream with an unknown sample count grows. Partial samples span pages.
struct Wave
{
    static constexpr unsigned columns = 112;
    std::array<std::array<Peak, columns>, 8> bins{ };
    std::array<Peak, 8> range{ };
    unsigned channel = 0, partial = 0;
    Offset frames = 0, scale = 1, value = 0;
    void consume(Wire samples, const pcm::layout &layout)
    {
        auto width = (layout.bits_per_sample_ + 7) / 8;
        for (auto byte : samples) {
            value |= Offset(std::to_integer<unsigned>(byte)) << (8 * partial);
            ++partial;
            if (partial < width)
                continue;
            if (frames == columns * scale) {
                for (auto &row : bins) {
                    for (unsigned i = 0; i < columns / 2; ++i) {
                        row[i] = row[i * 2];
                        row[i].include(row[i * 2 + 1].low);
                        row[i].include(row[i * 2 + 1].high);
                    }
                    std::fill(row.begin() + columns / 2, row.end(), Peak{ });
                }
                scale *= 2;
            }
            auto sign = Offset{ 1 } << (8 * width - 1);
            auto sample = int(int64_t(value ^ sign) - int64_t(sign));
            bins[channel][size_t(frames / scale)].include(sample);
            range[channel].include(sample);
            if (++channel == layout.channels_) {
                channel = 0;
                ++frames;
            }
            value = 0;
            partial = 0;
        }
    }
    void render(Inspection &s, pcm::layout layout)
    {
        if (!frames)
            return;
        auto &a = s.a;
        unsigned height = std::min(48u, 112 / layout.channels_);
        a.thumbHeight = height * layout.channels_;
        a.thumbWidth = columns;
        a.thumbnail.resize(a.thumbHeight * columns * 4);
        for (unsigned c = 0; c < layout.channels_; ++c) {
            s.field("Channel " + to_string(c + 1), 0, 0, frames, 0, Kind::Scope,
                    "Signed PCM · min " + to_string(range[c].low) + " · max "
                            + to_string(range[c].high));
            auto y = [height, layout, c](int v) {
                auto peak = int64_t{ 1 } << (layout.bits_per_sample_ - 1);
                auto sample = std::clamp<int64_t>(v, -peak, peak - 1);
                return c * height + unsigned((peak - 1 - sample) * (height - 2) / (2 * peak - 1));
            };
            for (unsigned x = 0; x < columns; ++x) {
                auto &bin = bins[c][size_t(x * frames / columns / scale)];
                for (auto row = y(bin.high); row <= y(bin.low); ++row) {
                    auto at = (row * columns + x) * 4;
                    a.thumbnail[at] = Byte{ 105 };
                    a.thumbnail[at + 1] = Byte{ 215 };
                    a.thumbnail[at + 2] = Byte{ 189 };
                    a.thumbnail[at + 3] = Byte{ 255 };
                }
            }
        }
    }
};
} // namespace
void inspectFlac(Source &source, Analysis &a, const Limits &l, StopToken stop)
{
    Inspection s{ a, l, stop };
    if (!s.load(source))
        return;
    // The decoder exposes a default PCM format before STREAMINFO is valid.
    // Use only the inspected layout, even on a later frame failure.
    auto header = flac::inspect(s.bytes);
    auto info = header.value_if();
    s.field("Native FLAC", 0, 4);
    size_t i = 4;
    Offset digestNode = 0;
    std::string digest = "unavailable";
    while (i + 4 <= s.bytes.size() && s.active()) {
        auto type = s.number(i, 1);
        auto count = size_t(s.number(i + 1, 3, true));
        if (count > s.bytes.size() - i - 4)
            break;
        auto id = s.field((type & 127) ? "Metadata" : "STREAMINFO", i, count + 4, type & 127, 0,
                          Kind::Scope);
        if (!(type & 127) && count == 34) {
            s.field("Minimum block", i + 4, 2, s.number(i + 4, 2, true), id);
            s.field("Maximum block", i + 6, 2, s.number(i + 6, 2, true), id);
            if (i == 4 && info) {
                bool present = s.number(i + 22, 8) || s.number(i + 30, 8);
                digest = present ? "pending" : "absent";
                digestNode = s.field("PCM MD5", i + 22, 16, 0, id, Kind::Integrity);
            }
        }
        i += count + 4;
        if (type & 128)
            break;
    }
    auto decoder = std::make_unique<flac::decoder>();
    flac::limits caps{ l.output, l.input, l.metadata };
    Bytes scratch(decoder->workspace_size(caps));
    if (!s.check(decoder->reset(caps, scratch)))
        return;
    // Header, sample widths and frame bytes must refer to the same file
    // contents even if the original source changes between reads.
    Memory snapshot(std::move(s.bytes));
    Wave wave;
    drive(snapshot, a, l, stop, *decoder, [&](auto input, bool final, auto page, unsigned work) {
        auto next = decoder->step(input, final, page, work);
        auto p = decoder->progress();
        if (p.written_ && info)
            wave.consume(page.first(p.written_), info->format_);
        return next;
    });
    if (decoder->md5_verified())
        digest = "passed";
    if (a.status == Status::Integrity) {
        // STREAMINFO starts at byte 8. Its MD5 field follows 18 bytes of
        // stream properties. The frame CRCs occur after the metadata.
        if (a.errorBit == 26 * 8) {
            digest = "failed";
            a.diagnostic = "FLAC stream MD5 mismatch";
        } else {
            a.diagnostic = a.field == int(field::header_checksum) ? "FLAC frame header CRC mismatch"
                                                                  : "FLAC frame CRC mismatch";
        }
    }
    if (digestNode)
        a.nodes[size_t(digestNode - 1)].text = "Stream MD5 " + digest;
    if (info) {
        auto layout = info->format_;
        a.description = to_string(layout.sample_rate_) + " Hz · " + to_string(layout.channels_)
                + " channels · " + to_string(layout.bits_per_sample_) + " bit signed PCM · ";
    }
    a.description += "CRC-checked frames " + to_string(a.validatedFrames) + " · MD5 " + digest;
    if (a.status != Status::Complete)
        return;
    if (i < snapshot.size()) {
        auto id =
                s.field("Audio frames", i, snapshot.size() - i, a.validatedFrames, 0, Kind::Scope);
        if (id) {
            a.nodes.back().mapping = Mapping::Enclosing;
            a.nodes.back().output = { 0, a.delivered };
        }
    }
    if (info)
        wave.render(s, info->format_);
}
void inspectSeven(Source &source, Analysis &a, const Limits &l, StopToken stop)
{
    Inspection s{ a, l, stop };
    if (!s.load(source))
        return;
    namespace sz = seven_zip;
    sz::limits caps{ std::max(l.input, a.size), l.output, l.output, l.output };
    auto index = std::make_unique<sz::index>();
    auto reader = std::make_unique<sz::decoder>();
    Bytes directory(index->workspace_size(caps)), scratch;
    if (!s.check(index->reset(a.size, caps, directory)))
        return;
    s.field("Start header", 0, 32);
    s.field("Start CRC32", 8, 4, s.number(8, 4), 0, Kind::Integrity);
    auto packed = s.number(12, 8), length = s.number(20, 8);
    if (a.size >= 32 && packed <= a.size - 32) {
        s.field("Packed streams", 32, packed, packed, 0, Kind::Scope);
        s.field(s.number(32 + packed, 1) == 23 ? "Encoded next header" : "Next header", 32 + packed,
                length, length);
        s.field("Next header CRC32", 28, 4, s.number(28, 4), 0, Kind::Integrity);
    }
    Offset chosen = 0;
    while (s.active()) {
        auto step = index->step(*s.ranges, l.quota);
        if (!s.check(step))
            return;
        if (*step.value_if() == sz::index_status::done)
            break;
        if (*step.value_if() != sz::index_status::entry)
            continue;
        auto &entry = index->current();
        auto &info = entry.info();
        bool file = info.kind_ == archive::kind::regular;
        auto filters = entry.filters();
        std::string coder = entry.compression() == sz::method::lzma ? "LZMA"
                : entry.compression() == sz::method::lzma2          ? "LZMA2"
                                                                    : "Copy";
        if (filters.delta_distance_)
            coder += " + Delta " + to_string(filters.delta_distance_);
        if (filters.branch_ != xz::bcj::none)
            coder += filters.branch_ == xz::bcj::arm ? " + ARM" : " + PowerPC";
        auto text = to_string(info.size_.value_or(0)) + " bytes · " + coder + " · "
                + (entry.solid() ? "solid " : "") + "folder " + to_string(entry.folder_bytes())
                + " bytes · enclosing archive range";
        if (entry.packed_crc())
            text += " · packed CRC " + to_string(*entry.packed_crc());
        if (entry.folder_crc())
            text += " · folder CRC " + to_string(*entry.folder_crc());
        if (entry.file_crc())
            text += " · file CRC " + to_string(*entry.file_crc());
        auto id = s.field(entryName(info), 0, a.size, info.index_ + 1, 0,
                          file ? Kind::Unit : Kind::Scope, file ? text : "Directory");
        if (file && info.index_ + 1 == l.unit) {
            chosen = id;
            a.unit = l.unit;
            scratch.resize(entry.workspace_size());
            if (!s.check(reader->reset(entry, caps, scratch)))
                return;
        }
    }
    if (!l.unit || !s.active())
        return;
    if (!a.unit)
        return a.fail(Status::Invalid, "No such 7z entry");
    s.selected(*reader);
    if (a.status != Status::Complete)
        return;
    a.verified = reader->metadata().verified_ ? a.delivered : 0;
    a.description = "Replayed " + to_string(reader->replayed_bytes()) + " folder bytes";
    if (chosen) {
        auto &node = a.nodes[size_t(chosen - 1)];
        node.output = { 0, a.delivered };
        node.mapping = Mapping::Enclosing;
    }
}
} // namespace dacoviewer
