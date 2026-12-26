#include <charconv>
#include "inspect.h"
#include <dacoexec/tar_decoder.hpp>
#include <dacoexec/zip_decoder.hpp>
namespace dacoviewer {
namespace {
using namespace dacoexec;
using std::to_string;
void inspectZip(Inspection &s)
{
    auto &a = s.a;
    auto &l = s.limits;
    auto index = std::make_unique<zip::index>();
    zip::limits caps{ std::max(l.input, a.size), l.output, 100000, l.metadata };
    if (!s.check(index->reset(a.size, caps)))
        return;
    zip::entry selected{ };
    Bytes name;
    Offset central = 0, end = 0, unit = 0;
    while (s.active()) {
        auto next = index->step(*s.ranges, l.quota);
        if (!s.check(next))
            return;
        if (*next.value_if() == zip::index_status::done)
            break;
        if (*next.value_if() != zip::index_status::entry)
            continue;
        auto item = index->current();
        auto &info = item.info_;
        if (!info.index_)
            central = item.directory_offset_;
        end = item.directory_end_;
        auto n = central;
        auto length = 46 + s.number(n + 28, 2) + s.number(n + 30, 2) + s.number(n + 32, 2);
        auto file = info.kind_ == archive::kind::regular;
        auto id = s.field(
                entryName(info), central, length, info.index_ + 1, 0,
                file ? Kind::Unit : Kind::Scope,
                std::string(file ? (item.method_ == zip::method::store ? "Store" : "DEFLATE")
                                 : "Directory")
                        + " · " + to_string(*info.compressed_size_) + " packed · "
                        + to_string(*info.size_) + " bytes" + (item.wide_sizes_ ? " · ZIP64" : ""));
        s.field("Flags", central + 8, 2, item.flags_, id);
        s.field("CRC32", central + 16, 4, item.crc_, id, Kind::Integrity);
        s.field("Local header", item.local_offset_, 30, item.local_offset_, id);
        if (file && info.index_ + 1 == l.unit) {
            selected = item;
            name.assign(info.name_.begin(), info.name_.end());
            selected.info_.name_ = name;
            unit = id;
        }
        central += length;
    }
    if (!s.active())
        return;
    bool wide = s.number(end, 4) == 0x06064b50;
    s.field(wide ? "ZIP64 end records" : "End record", end, a.size - end);
    if (!s.active() || !l.unit)
        return;
    if (name.empty())
        return a.fail(Status::Invalid, "No such file entry");
    a.unit = l.unit;
    if (*selected.info_.compressed_size_ > l.input)
        return a.fail(Status::Limit, "Selection input budget reached");
    auto decoder = std::make_unique<zip::decoder>();
    if (!s.check(decoder->reset(selected, caps)))
        return;
    s.selected(*decoder);
    if (a.status != Status::Complete)
        return;
    auto off = selected.local_offset_;
    auto start = off + 30 + s.number(off + 26, 2) + s.number(off + 28, 2);
    if (!s.active())
        return;
    auto packed = *selected.info_.compressed_size_;
    auto payload = s.field("Payload", start, packed, packed, unit, Kind::Scope);
    if (payload) {
        auto &node = a.nodes.back();
        node.output = { 0, a.delivered };
        node.mapping = selected.method_ == zip::method::store ? Mapping::Exact : Mapping::Enclosing;
        node.verified = a.verified > 0;
    }
    if (selected.flags_ & 8) {
        auto at = start + packed;
        auto signature = s.number(at, 4) == 0x08074b50 && s.number(at + 4, 4) == selected.crc_;
        auto width = selected.wide_sizes_ || s.number(off + 18, 4) == UINT32_MAX
                || s.number(off + 22, 4) == UINT32_MAX;
        s.field("Data descriptor", at, (width ? 20u : 12u) + (signature ? 4u : 0u), 0, unit);
    }
    if (!s.active())
        return;
    a.description = "CRC32 passed";
    if (selected.method_ == zip::method::deflate)
        s.nested(Format::Deflate, { { start, start + packed } }, payload, true);
}
template <class Decoder>
bool unwrapTar(Source &source, Inspection &s)
{
    auto limits = s.limits;
    limits.output = std::min<Offset>(limits.output, 32u << 20);
    limits.preview = size_t(limits.output);
    auto decoder = std::make_unique<Decoder>();
    Bytes scratch;
    if constexpr (requires { Decoder::workspace_size(); }) {
        scratch.resize(Decoder::workspace_size());
        if (!s.check(decoder->reset({ limits.output }, scratch)))
            return false;
    } else if (!s.check(decoder->reset({ limits.output })))
        return false;
    Analysis outer;
    drive(source, outer, limits, s.stop, *decoder,
          [&](auto input, bool final, auto output, unsigned quota) {
              return decoder->step(input, final, output, quota);
          });
    s.a.consumed = outer.consumed;
    s.a.logicalBits = outer.logicalBits;
    if (outer.status != Status::Complete) {
        s.a.code = outer.code;
        s.a.field = outer.field;
        s.a.fail(outer.status, outer.diagnostic, outer.errorBit);
        return false;
    }
    s.bytes = std::move(outer.preview);
    return true;
}
struct TarFields
{
    Inspection &s;
    bool raw;
    Offset field(std::string label, Offset start, Offset size, Offset value = 0, Offset parent = 0,
                 Kind kind = Kind::Field, std::string text = { })
    {
        if (!raw)
            text += " · Logical TAR bytes [" + to_string(start) + ", " + to_string(start + size)
                    + ")";
        return s.field(std::move(label), raw ? start : 0, raw ? size : s.a.size, value, parent,
                       kind, std::move(text));
    }
    Offset octal(size_t at, size_t size)
    {
        Offset n = 0;
        for (auto byte : Wire(s.bytes).subspan(at, size)) {
            unsigned v = std::to_integer<unsigned>(byte);
            if (v >= '0' && v <= '7')
                n = n * 8 + v - '0';
        }
        return n;
    }
    std::string name(size_t at, size_t size)
    {
        auto part = Wire(s.bytes).subspan(at, size);
        auto n = size_t(std::ranges::find(part, Byte{ }) - part.begin());
        return escaped(part.first(n));
    }
    void header(size_t at, Offset id, bool pax = false)
    {
        auto prefix = name(at + 345, 155);
        field(pax ? "pax header name" : "Original name", at, 100, 0, id, Kind::Field,
              name(at, 100));
        if (!prefix.empty())
            field("Original prefix", at + 345, 155, 0, id, Kind::Field, prefix);
        field(pax ? "pax header size" : "Original size", at + 124, 12, octal(at + 124, 12), id);
        field("Modified time", at + 136, 12, octal(at + 136, 12), id);
        field("Header checksum", at + 148, 8, octal(at + 148, 8), id, Kind::Integrity);
        field("Type", at + 156, 1, s.number(at + 156, 1), id);
    }
    size_t extensions(size_t at, size_t end)
    {
        while (at + 512 <= end && s.active()) {
            auto type = s.number(at + 156, 1);
            if (type != 'g' && type != 'x')
                break;
            auto n = octal(at + 124, 12);
            if (n > end - at - 512)
                return end;
            auto id =
                    field(type == 'g' ? "Global pax" : "Local pax", at, 512 + n, n, 0, Kind::Scope);
            header(at, id, true);
            at += 512;
            auto last = at + size_t(n);
            while (at < last && s.active()) {
                auto first = reinterpret_cast<const char *>(s.bytes.data() + at);
                size_t len = 0;
                auto result = std::from_chars(first, first + (last - at), len);
                if (result.ec != std::errc{ } || len > last - at || len < 3)
                    return end;
                auto line = Wire(s.bytes).subspan(at, len - 1);
                field("pax attribute", at, len, len, id, Kind::Field, escaped(line));
                at += len;
            }
            auto pad = (512 - at % 512) % 512;
            if (pad)
                field("pax padding", at, pad, pad, id);
            at += pad;
        }
        return at;
    }
};
void inspectTar(Inspection &s)
{
    auto &a = s.a;
    auto &l = s.limits;
    bool raw = a.format == Format::Tar;
    TarFields fields{ s, raw };
    auto reader = std::make_unique<tar::decoder>();
    tar::limits caps{ s.bytes.size(), l.output, l.output, l.output, 100000, l.metadata };
    Bytes output(65536);
    std::optional<Offset> selected;
    if (l.unit)
        selected = l.unit - 1;
    if (!s.check(reader->reset(caps, selected)))
        return;
    auto pending = Wire(s.bytes);
    Offset after = 0;
    a.description = raw ? "Header checks only · no payload checksum"
                        : "Wrapped TAR · logical entries share the compressed stream";
    while (s.active()) {
        auto next = reader->step(pending, true, output, l.quota);
        auto p = reader->progress();
        recordProgress(a, p);
        pending = pending.subspan(p.consumed_);
        s.publish(Wire(output).first(p.written_));
        if (!s.check(next)) {
            if (!raw && a.errorBit) {
                a.diagnostic += " at logical TAR bit " + to_string(*a.errorBit);
                a.errorBit.reset();
            }
            return;
        }
        if (*next.value_if() == tar::status::done) {
            // A global pax record need not be followed by a regular entry.
            after = fields.extensions(size_t(after), s.bytes.size());
            if (!s.active())
                return;
            if (after < s.bytes.size())
                fields.field("End markers and padding", after, s.bytes.size() - after);
            if (l.unit) {
                a.status = Status::Complete;
                if (!raw)
                    a.verified = p.verified_bytes_;
            }
            return;
        }
        if (*next.value_if() != tar::status::entry)
            continue;
        auto info = reader->current();
        auto length = *info.size_;
        auto start = p.input_bytes_;
        if (start > after + 512)
            fields.extensions(size_t(after), size_t(start - 512));
        auto id = fields.field(entryName(info), start - 512, 512, info.index_ + 1, 0,
                               info.kind_ == archive::kind::regular ? Kind::Unit : Kind::Scope,
                               "Effective path " + escaped(info.name_) + " · " + to_string(length)
                                       + " bytes");
        fields.header(size_t(start - 512), id);
        if (length > s.bytes.size() - start)
            return a.fail(Status::Truncated, "Incomplete TAR data");
        auto data = fields.field("Data", start, length, length, id, Kind::Scope,
                                 "Effective entry size " + to_string(length));
        if (info.index_ + 1 == l.unit) {
            a.unit = l.unit;
            if (data) {
                auto &node = a.nodes.back();
                node.output = { 0, length };
                node.mapping = raw ? Mapping::Exact : Mapping::Enclosing;
            }
        }
        after = start + length;
        auto pad = (512 - length % 512) % 512;
        if (pad)
            fields.field("Padding", after, pad, pad, id);
        after += pad;
    }
}
} // namespace
void inspectArchive(Source &source, Analysis &a, const Limits &limits, StopToken stop)
{
    Inspection s{ a, limits, stop };
    if (!s.load(source))
        return;
    if (a.format == Format::Zip)
        return inspectZip(s);
    if (a.format == Format::Tar)
        return inspectTar(s);
    if (a.format == Format::TarGzip && !unwrapTar<dacoexec::gzip::decoder>(source, s))
        return;
    if (a.format == Format::TarBzip && !unwrapTar<dacoexec::bzip2::decoder>(source, s))
        return;
    // The compressed decoder owns the physical input cursor. The inner
    // reader's position is relative to the expanded TAR stream only.
    auto physical = a.consumed;
    auto bits = a.logicalBits;
    inspectTar(s);
    a.description += " · Scanned " + std::to_string(a.consumed) + " logical TAR bytes";
    a.consumed = physical;
    a.logicalBits = bits;
}
} // namespace dacoviewer
