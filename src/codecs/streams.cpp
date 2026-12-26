#include "inspect.h"
#include <dacoexec/brotli_decoder.hpp>
#include <dacoexec/lzma_decoder.hpp>
#include <dacoexec/lzma2_decoder.hpp>
#include <dacoexec/xz_decoder.hpp>
#include <dacoexec/zstd_decoder.hpp>

namespace dacoviewer {
namespace {
using namespace dacoexec;
constexpr unsigned dictionaryCap = 16u << 20;

template <class Decoder, class Policy>
void stream(Source &source, Inspection &s, Policy policy)
{
    auto decoder = std::make_unique<Decoder>();
    auto count = decoder->workspace_size(policy);
    if (!count || count > 32u << 20)
        return s.a.fail(Status::Limit, "Unsupported workspace requirement");
    Bytes scratch(count);
    if (!s.check(decoder->reset(policy, scratch)))
        return;
    drive(source, s.a, s.limits, s.stop, *decoder,
          [&](auto input, bool final, auto page, unsigned work) {
              return decoder->step(input, final, page, work);
          });
}
// Only publish units where the structural reader and the incremental
// decoder independently agree on the end byte. Skippable Zstd frames
// advance the decoder counter without acquiring a selectable ordinal.
struct Boundaries
{
    struct Boundary
    {
        Offset end, plain;
    };
    std::vector<Boundary> ends;
    unsigned ordinal = 0;
    Offset selected = 0;
    void unit(Inspection &s, Offset start, Offset end, bool checked)
    {
        auto found = std::ranges::lower_bound(ends, end, { }, &Boundary::end);
        if (found == ends.end() || found->end != end)
            return;
        auto number = ++ordinal;
        auto label = s.a.format == Format::Xz ? "XZ stream " : "Zstandard frame ";
        auto id = s.field(label + std::to_string(number), start, end - start, number, 0, Kind::Unit,
                          checked ? "Checksum passed" : "No payload checksum");
        if (number == s.limits.unit)
            selected = id;
        if (!id || s.limits.unit)
            return;
        auto &node = s.a.nodes.back();
        node.output = { found == ends.begin() ? 0 : std::prev(found)->plain, found->plain };
        node.mapping = Mapping::Enclosing;
    }
};
// Recover field boundaries from the wire independently of decoder read-ahead.
void zstdFields(Inspection &s, Boundaries &frames)
{
    size_t i = 0;
    while (i < s.a.consumed && i + 4 <= s.bytes.size() && s.active()) {
        auto magic = s.number(i, 4);
        if ((magic & 0xfffffff0) == 0x184d2a50) {
            auto n = size_t(s.number(i + 4, 4));
            if (n > s.bytes.size() - i - 4 || i + 8 + n > s.bytes.size())
                return;
            s.field("Skippable frame", i, 8 + n, n);
            i += 8 + n;
            continue;
        }
        if (magic != 0xfd2fb528 || i + 5 > s.bytes.size())
            return;
        auto at = i;
        i += 4;
        auto flags = s.number(i++, 1);
        bool single = (flags & 32) != 0;
        constexpr unsigned lengths[] = { 0, 1, 2, 4 };
        auto dictionary = lengths[flags & 3];
        auto sizeBytes = (flags >> 6) ? 1u << (flags >> 6) : unsigned(single);
        auto headerSize = 5 + !single + dictionary + sizeBytes;
        if (headerSize > s.bytes.size() - at) {
            s.field("Frame flags", at + 4, 1, flags);
            return;
        }
        auto id = s.field("Frame header", at, headerSize, flags, 0, Kind::Scope);
        if (!single) {
            auto w = s.number(i, 1);
            Offset base = Offset{ 1 } << (10 + (w >> 3));
            s.field("Window", i++, 1, base + base / 8 * (w & 7), id);
        }
        if (dictionary) {
            s.field("Dictionary ID", i, dictionary, s.number(i, dictionary), id);
            i += dictionary;
        }
        if (sizeBytes) {
            auto size = s.number(i, sizeBytes) + (sizeBytes == 2 ? 256 : 0);
            s.field(single ? "Content and window size" : "Content size", i, sizeBytes, size, id);
            i += sizeBytes;
        }
        bool last = false;
        while (!last && s.active()) {
            if (i + 3 > s.bytes.size())
                return;
            auto header = s.number(i, 3);
            last = (header & 1) != 0;
            auto type = (header >> 1) & 3;
            if (type == 3)
                return;
            auto n = size_t(type == 1 ? 1 : header >> 3);
            if (n > s.bytes.size() - i - 3)
                return;
            s.field(type == 0           ? "Raw block"
                            : type == 1 ? "RLE block"
                                        : "Compressed block",
                    i, n + 3, header >> 3);
            i += n + 3;
        }
        if (flags & 4) {
            s.field("Content checksum", i, 4, s.number(i, 4), 0, Kind::Integrity);
            i += 4;
        }
        frames.unit(s, at, i, (flags & 4) != 0);
    }
}
size_t chunks(Inspection &s, size_t i, Offset parent)
{
    while (i < s.bytes.size() && s.active()) {
        unsigned control = unsigned(s.number(i, 1));
        if (!control) {
            s.field("End of LZMA2", i, 1, 0, parent);
            return i + 1;
        }
        if (control < 128 && control > 2)
            return 0;
        bool stored = control < 128;
        unsigned head = stored ? 3 : control >= 192 ? 6 : 5;
        auto packed = size_t(s.number(i + (stored ? 1 : 3), 2, true) + 1);
        if (i + head + packed > s.bytes.size())
            return 0;
        auto plain = stored ? packed : ((control & 31) << 16) + s.number(i + 1, 2, true) + 1;
        auto id = s.field(stored ? "Stored chunk" : "Compressed chunk", i, head + packed, plain,
                          parent, Kind::Scope);
        s.field(control == 1 || control >= 224 ? "Reset dictionary"
                        : control >= 160       ? "Reset state"
                                               : "Continue",
                i, 1, control, id);
        if (head == 6)
            s.field("Properties", i + 5, 1, s.number(i + 5, 1), id);
        i += head + packed;
    }
    return 0;
}
std::optional<Offset> vli(Inspection &s, size_t &i, size_t end)
{
    Offset result = 0;
    for (unsigned shift = 0; shift < 63 && i < end; shift += 7) {
        auto byte = s.number(i++, 1);
        result |= (byte & 127) << shift;
        if (byte < 128)
            return result;
    }
    return { };
}
void xzFields(Inspection &s, Boundaries &frames)
{
    size_t i = 0;
    auto end = s.bytes.size();
    while (i < s.a.consumed && i + 12 <= end && s.active()) {
        if (s.number(i, 6, true) != 0xfd377a585a00)
            return;
        auto start = i;
        auto check = s.number(i + 7, 1);
        auto checkSize = check == 1 ? 4u : check == 4 ? 8u : 0u;
        s.field("XZ stream header", i, 12, check);
        if (check && !checkSize)
            return;
        i += 12;
        auto tag = s.number(i, 1);
        while (tag && s.active()) {
            auto header = 4 * size_t(tag + 1);
            if (i + header > end)
                return;
            auto flags = s.number(i + 1, 1);
            auto id = s.field("Block header", i, header, flags, 0, Kind::Scope);
            auto cursor = i + 2;
            auto fieldsEnd = i + header - 4; // Exclude the header CRC.
            if (((flags & 64) && !vli(s, cursor, fieldsEnd))
                || ((flags & 128) && !vli(s, cursor, fieldsEnd)))
                return;
            for (unsigned k = 0; k <= (flags & 3); ++k) {
                auto at = cursor;
                auto filter = vli(s, cursor, fieldsEnd);
                auto size = vli(s, cursor, fieldsEnd);
                if (!filter || !size || *size > fieldsEnd - cursor)
                    return;
                cursor += size_t(*size);
                s.field(*filter == 33          ? "LZMA2"
                                : *filter == 3 ? "Delta"
                                : *filter == 5 ? "PowerPC"
                                : *filter == 7 ? "ARM"
                                               : "Unknown filter",
                        at, cursor - at, *filter, id);
                if (k == (flags & 3) && *filter != 33)
                    return;
            }
            i = chunks(s, i + header, 0);
            if (!i)
                return;
            i = (i + 3) & ~size_t(3);
            if (checkSize)
                s.field(checkSize == 4 ? "CRC32" : "CRC64", i, checkSize, s.number(i, checkSize), 0,
                        Kind::Integrity);
            i += checkSize;
            tag = s.number(i, 1);
        }
        auto index = i++;
        auto count = vli(s, i, end);
        if (!count)
            return;
        for (Offset j = 0; j < *count; ++j) {
            if (!s.active() || !vli(s, i, end) || !vli(s, i, end))
                return;
        }
        i = ((i + 3) & ~size_t(3)) + 4;
        s.field("Index", index, i - index, *count);
        s.field("Footer", i, 12);
        i += 12;
        frames.unit(s, start, i, check != 0);
        auto padding = i;
        while (i < end && !s.number(i, 1)) {
            if (i % 65536 == 0 && !s.active())
                return;
            ++i;
        }
        if (padding != i)
            s.field("Stream padding", padding, i - padding);
    }
}
template <class Decoder, class Policy>
void framed(Source &source, Inspection &s, Policy policy)
{
    auto &a = s.a;
    auto decoder = std::make_unique<Decoder>();
    Bytes scratch(decoder->workspace_size(policy));
    if (!s.check(decoder->reset(policy, scratch)))
        return;
    Boundaries frames;
    auto maxFrames = std::min<size_t>(s.limits.metadata / sizeof(Boundaries::Boundary), 65536);
    // One transition per step prevents two complete frames from collapsing
    // into the same cumulative progress report.
    // Selection scans establish boundaries and diagnostics only. A failed
    // lookup must never publish the concatenated stream as the selection.
    Analysis index;
    auto &scan = s.limits.unit ? index : a;
    auto budget = s.limits;
    if (s.limits.unit)
        budget.preview = 0;
    drive(source, scan, budget, s.stop, *decoder, [&](auto input, bool final, auto page, unsigned) {
        auto result = decoder->step(input, final, page, 1);
        auto p = decoder->progress();
        if (p.frames_ > frames.ends.size() && frames.ends.size() < maxFrames)
            frames.ends.push_back({ p.input_bytes_, p.decoded_bytes_ });
        return result;
    });
    if (s.limits.unit) {
        a.consumed = index.consumed;
        a.logicalBits = index.logicalBits;
        a.status = index.status;
        a.diagnostic = std::move(index.diagnostic);
        a.errorBit = index.errorBit;
        a.code = index.code;
        a.field = index.field;
    }
    if (a.status == Status::Io || a.status == Status::Pending || a.status == Status::Internal
        || !s.active())
        return;
    // Even rejected frames may have useful headers. Only decoder-confirmed
    // boundaries can produce a selectable unit or a successful check.
    a.extraMetadata += frames.ends.size() * sizeof(Boundaries::Boundary);
    if (a.format == Format::Zstd)
        zstdFields(s, frames);
    else
        xzFields(s, frames);
    if (!s.limits.unit || !s.active())
        return;
    if (!frames.selected) {
        if (a.status == Status::Complete)
            a.fail(Status::Limit, "Requested unit unavailable within the index budget");
        return;
    }
    auto &unit = a.nodes[size_t(frames.selected - 1)];
    auto slice = Slice::make(source, unit.bits.begin / 8, unit.bits.length() / 8);
    if (!slice)
        return a.fail(Status::Invalid, "Invalid stream extent");
    // Reserve the first pass against the same output budget. A fresh
    // decoder session gives this unit its own integrity prefix.
    budget.preview = s.limits.preview;
    budget.output -= index.delivered;
    policy.max_output_bytes_ = budget.output;
    Analysis child;
    child.format = a.format;
    if (!s.check(decoder->reset(policy, scratch)))
        return;
    drive(*slice, child, budget, s.stop, *decoder,
          [&](auto input, bool final, auto page, unsigned work) {
              return decoder->step(input, final, page, work);
          });
    a.unit = s.limits.unit;
    a.preview = std::move(child.preview);
    a.stats.plain = child.stats.plain;
    a.delivered = child.delivered;
    a.decoded = child.decoded;
    a.reserved = child.reserved;
    a.verified = child.verified;
    a.blocks = child.blocks;
    a.validatedFrames = child.validatedFrames;
    a.description = unit.label;
    if (child.status != Status::Complete) {
        a.code = child.code;
        a.field = child.field;
        a.fail(child.status, child.diagnostic,
               child.errorBit ? std::optional(*child.errorBit + unit.bits.begin) : std::nullopt);
        return;
    }
    unit.output = { 0, a.delivered };
    unit.mapping = Mapping::Enclosing;
    unit.verified = a.verified && a.delivered == a.verified;
}
void brotliFields(Inspection &s)
{
    if (s.bytes.empty())
        return;
    auto byte = s.number(0, 1);
    if ((byte & 0x7f) == 0x11) {
        s.a.add({ 0, 0, Kind::Field, "Reserved window extension", { 0, 7 }, 0x11, { }, Order::Lsb },
                s.limits);
        return;
    }
    auto high = (byte >> 1) & 7, low = (byte >> 4) & 7;
    auto exponent = !(byte & 1) ? 16 : high ? 17 + high : low ? 8 + low : 17;
    Offset width = !(byte & 1) ? 1u : high ? 4u : 7u;
    s.a.add({ 0, 0, Kind::Field, "Window exponent", { 0, width }, exponent, { }, Order::Lsb },
            s.limits);
    s.field("Brotli stream", 0, s.bytes.size(), s.a.blocks, 0, Kind::Scope,
            "Meta-block count · no checksum");
}
} // namespace
void inspectStream(Source &source, Analysis &a, const Limits &l, StopToken stop)
{
    Inspection s{ a, l, stop };
    if (!s.load(source))
        return;
    switch (a.format) {
    case Format::Zstd:
        return framed<zstd::decoder>(source, s,
                                     zstd::limits{ l.output, l.input, dictionaryCap, l.metadata });
    case Format::Xz:
        return framed<xz::decoder>(source, s,
                                   xz::limits{ .max_output_bytes_ = l.output,
                                               .max_input_bytes_ = l.input,
                                               .max_metadata_bytes_ = l.metadata,
                                               .max_dictionary_bytes_ = dictionaryCap });
    case Format::Brotli:
        stream<brotli::decoder>(source, s, brotli::limits{ l.output, l.input, l.metadata });
        brotliFields(s);
        break;
    case Format::Lzma2:
    case Format::RawLzma:
    case Format::Lzma: {
        if (a.format != Format::Lzma && (l.dictionary < 4096 || l.dictionary > dictionaryCap))
            return a.fail(Status::Limit, "Choose a raw dictionary from 4096 to 16777216 bytes");
        if (a.format == Format::Lzma2) {
            chunks(s, 0, 0);
            stream<lzma2::decoder>(source, s,
                                   lzma2::limits{ .max_output_bytes_ = l.output,
                                                  .max_input_bytes_ = l.input,
                                                  .dictionary_size_ = l.dictionary });
            break;
        }
        lzma::limits caps{ l.output, l.input, dictionaryCap, 12 };
        if (a.format == Format::RawLzma) {
            if (l.lc > 8 || l.lp > 4 || l.pb > 4)
                return a.fail(Status::Invalid, "Invalid literal or position properties");
            caps.raw_ = lzma::raw_stream{ { l.dictionary, l.lc, l.lp, l.pb } };
            if (l.rawSize != UINT64_MAX)
                caps.raw_->size_ = l.rawSize;
            s.field("Raw LZMA1", 0, a.size, l.dictionary);
        } else {
            auto p = s.number(0, 1);
            s.field("Properties", 0, 1, p, 0, Kind::Field,
                    "lc " + std::to_string(p % 9) + " · lp " + std::to_string((p / 9) % 5)
                            + " · pb " + std::to_string(p / 45));
            s.field("Dictionary", 1, 4, s.number(1, 4));
            auto n = s.number(5, 8);
            s.field(n == UINT64_MAX ? "Unknown output size" : "Output size", 5, 8, n);
        }
        stream<lzma::decoder>(source, s, caps);
        break;
    }
    default:
        return a.fail(Status::Unsupported, "Unknown stream");
    }
    a.verified = 0;
    a.description = "No checksum";
}
} // namespace dacoviewer
