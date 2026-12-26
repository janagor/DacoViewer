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
    zip::limits caps{ l.input, l.output, 100000, l.metadata };
    if (!s.check(index->reset(a.size, caps)))
        return;
    archive::memory_source input{ s.bytes };
    zip::entry selected{ };
    Bytes name;
    Offset central = 0, end = 0, unit = 0;
    while (s.active()) {
        auto next = index->step(input, l.quota);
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
        auto n = size_t(central);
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
    bool wide = s.number(size_t(end), 4) == 0x06064b50;
    s.field(wide ? "ZIP64 end records" : "End record", end, a.size - end);
    if (!l.unit)
        return;
    if (name.empty())
        return a.fail(Status::Invalid, "No such file entry");
    a.unit = l.unit;
    auto decoder = std::make_unique<zip::decoder>();
    if (!s.check(decoder->reset(selected, caps)))
        return;
    s.selected(*decoder);
    if (a.status != Status::Complete)
        return;
    auto off = size_t(selected.local_offset_);
    auto start = off + 30 + s.number(off + 26, 2) + s.number(off + 28, 2);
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
        auto signature = s.number(size_t(at), 4) == 0x08074b50
                && s.number(size_t(at + 4), 4) == selected.crc_;
        auto width = selected.wide_sizes_ || s.number(off + 18, 4) == UINT32_MAX
                || s.number(off + 22, 4) == UINT32_MAX;
        s.field("Data descriptor", at, (width ? 20u : 12u) + (signature ? 4u : 0u), 0, unit);
    }
    a.description = "Entry " + to_string(l.unit) + " · CRC32 passed";
    if (selected.method_ == zip::method::deflate)
        s.nested(Format::Deflate, { { start, start + packed } }, payload, true);
}
template <class Decoder>
void inspectTar(Inspection &s)
{
    auto &a = s.a;
    auto &l = s.limits;
    auto reader = std::make_unique<Decoder>();
    tar::limits caps{ l.input, l.output, l.output, l.output, 100000, l.metadata };
    Bytes scratch(reader->workspace_size()), output(65536);
    std::optional<Offset> selected;
    if (l.unit)
        selected = l.unit - 1;
    if (!s.check(reader->reset(caps, selected, scratch)))
        return;
    auto pending = Wire(s.bytes);
    bool raw = a.format == Format::Tar;
    Offset after = 0;
    a.description = raw ? "Header checks only · no payload checksum"
                        : "Wrapped TAR · logical entries share the compressed stream";
    while (s.active()) {
        auto next = reader->step(pending, true, output, l.quota);
        auto p = reader->progress();
        pending = pending.subspan(p.consumed_);
        s.publish(Wire(output).first(p.written_));
        if (!s.check(next))
            return;
        if (*next.value_if() == tar::status::done) {
            if (raw)
                s.field("End markers and padding", after, a.size - after);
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
        auto start = raw ? p.input_bytes_ : 0;
        if (raw && start > after + 512)
            s.field("pax extended records", after, start - 512 - after);
        auto id =
                s.field(entryName(info), raw ? start - 512 : 0, raw ? 512 : a.size, info.index_ + 1,
                        0, info.kind_ == archive::kind::regular ? Kind::Unit : Kind::Scope,
                        to_string(length) + " bytes");
        auto data = s.field(raw ? "Data" : "Enclosing stream", start, raw ? length : a.size, length,
                            id, Kind::Scope);
        if (info.index_ + 1 == l.unit) {
            a.unit = l.unit;
            if (data) {
                auto &node = a.nodes.back();
                node.output = { 0, length };
                node.mapping = raw ? Mapping::Exact : Mapping::Enclosing;
            }
        }
        if (raw) {
            after = start + length;
            auto pad = (512 - length % 512) % 512;
            if (pad)
                s.field("Padding", after, pad, pad, id);
            after += pad;
        }
    }
}
} // namespace
void inspectArchive(Source &source, Analysis &a, const Limits &limits, StopToken stop)
{
    Inspection s{ a, limits, stop };
    if (!s.load(source))
        return;
    switch (a.format) {
    case Format::Zip:
        return inspectZip(s);
    case Format::Tar:
        return inspectTar<dacoexec::tar::decoder>(s);
    case Format::TarGzip:
        return inspectTar<dacoexec::tar::gzip_decoder>(s);
    default:
        return inspectTar<dacoexec::tar::bzip2_decoder>(s);
    }
}
} // namespace dacoviewer
