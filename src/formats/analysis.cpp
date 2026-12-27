#include <dacoviewer/analysis.h>
#include <algorithm>
#include <cstring>

namespace dacoviewer {
void scanDrl(Source &, Analysis &, const Limits &, StopToken);
void summarize(Source &, Analysis &, const Limits &, StopToken);
#ifdef DACOVIEWER_CODEC
void inspectFlac(Source &, Analysis &, const Limits &, StopToken);
void inspectSeven(Source &, Analysis &, const Limits &, StopToken);
void inspectStream(Source &, Analysis &, const Limits &, StopToken);
void inspectImage(Source &, Analysis &, const Limits &, StopToken);
void inspectArchive(Source &, Analysis &, const Limits &, StopToken);
void decodeDrl(Source &, Analysis &, const Limits &, StopToken);
void decodeZlib(Source &, Analysis &, const Limits &, StopToken);
void decodeGzip(Source &, Analysis &, const Limits &, StopToken);
void decodeDeflate(Source &, Analysis &, const Limits &, StopToken);
void reconcile(Analysis &a)
{
    if (a.status == Status::Complete
        && (a.expected != a.delivered || a.delivered != a.verified || a.validatedFrames != a.frames
            || a.consumed != a.size)) {
        a.verified = 0;
        return a.fail(Status::Internal, "Decoder and structural index disagree");
    }
    for (auto &node : a.nodes) {
        if (node.kind == Kind::Packet && node.output.length() && node.output.end <= a.verified
            && node.output.end <= a.expected) {
            node.mapping = Mapping::Exact;
            node.verified = true;
        }
    }
}
#endif
void inspectDrl(Source &source, Analysis &a, const Limits &limits, StopToken stop)
{
    scanDrl(source, a, limits, stop);
#ifdef DACOVIEWER_CODEC
    if (a.status == Status::Cancelled || a.status == Status::Io || a.status == Status::Pending)
        return;
    auto structure = a.status;
    auto message = std::move(a.diagnostic);
    auto bit = a.errorBit;
    decodeDrl(source, a, limits, stop);
    if (structure != Status::Structure && a.status != Status::Cancelled && a.status != Status::Io
        && a.status != Status::Integrity)
        a.fail(structure, std::move(message), bit);
    reconcile(a);
#endif
}
namespace {
constexpr size_t recordCost = sizeof(Node) + 160;
}
size_t Analysis::remainingMetadata(const Limits &limits) const
{
    if (extraMetadata > limits.metadata)
        return 0;
    auto bytes = limits.metadata - size_t(extraMetadata);
    return nodes.size() <= bytes / recordCost ? bytes - nodes.size() * recordCost : 0;
}
size_t Analysis::remainingRecords(const Limits &limits, size_t extra) const
{
    auto bytes = remainingMetadata(limits);
    if (extra > bytes || nodes.size() >= limits.records)
        return 0;
    return std::min(limits.records - nodes.size(), (bytes - extra) / recordCost);
}
void Analysis::omit(Offset sequence, Offset count)
{
    omitted += count;
    if (count && sequence && (!firstOmitted || sequence < firstOmitted))
        firstOmitted = sequence;
}
Offset Analysis::add(Node node, const Limits &limits)
{
    const auto extra = node.widths.size() + node.text.size();
    if ((limits.detailFrom && node.bits.end <= *bitCount(limits.detailFrom))
        || !remainingRecords(limits, extra)) {
        omit(node.sequence);
        return 0;
    }
    extraMetadata += extra;
    node.id = nodes.size() + 1;
    nodes.push_back(node);
    return node.id;
}
void Analysis::fail(Status reason, std::string message, std::optional<Offset> bit)
{
    status = reason;
    diagnostic = std::move(message);
    errorBit = bit;
}
namespace {
#ifdef DACOVIEWER_CODEC
using Prefix = std::span<const Byte>;
bool starts(Prefix data, std::string_view magic)
{
    return data.size() >= magic.size() && std::memcmp(data.data(), magic.data(), magic.size()) == 0;
}
bool manual(Prefix)
{
    return false;
}
#endif
bool zlibHeader(std::span<const Byte> bytes)
{
    if (bytes.size() < 2)
        return false;
    auto cmf = std::to_integer<unsigned>(bytes[0]), flags = std::to_integer<unsigned>(bytes[1]);
    return (cmf & 15) == 8 && cmf < 128 && (cmf * 256 + flags) % 31 == 0;
}
void inspectZlib(Source &source, Analysis &a, const Limits &limits, StopToken stop)
{
    Byte header[2]{ };
    if (source.size() < 2)
        return a.fail(Status::Truncated, "Incomplete zlib header");
    if (auto status = readExact(source, 0, header, stop); status != Status::Complete)
        return a.fail(status, "Header read incomplete");
    auto cmf = std::to_integer<unsigned>(header[0]), flags = std::to_integer<unsigned>(header[1]);
    a.add({ 0, 0, Kind::Field, "CMF", { 0, 8 }, cmf }, limits);
    a.add({ 0, 0, Kind::Field, "FLG", { 8, 16 }, flags }, limits);
    a.add({ 0, 0, Kind::Field, "FDICT", { 13, 14 }, (flags >> 5) & 1, { }, Order::Lsb }, limits);
    if (!zlibHeader(header))
        return a.fail(Status::Invalid, "Invalid zlib header", 0);
    if (flags & 32)
        return a.fail(Status::Unsupported, "Preset dictionary required", 13);
#ifdef DACOVIEWER_CODEC
    decodeZlib(source, a, limits, stop);
#endif
}
bool gzipHeader(std::span<const Byte> bytes)
{
    return bytes.size() >= 2 && bytes[0] == Byte{ 31 } && bytes[1] == Byte{ 139 };
}
bool drl(std::span<const Byte> bytes)
{
    return bytes.size() >= 4 && std::memcmp(bytes.data(), "DRL1", 4) == 0;
}
void raw(Source &source, Analysis &result, const Limits &limits, StopToken stop)
{
#ifdef DACOVIEWER_CODEC
    if (source.size() >= 13) {
        Byte header[5]{ };
        if (readExact(source, 0, header, stop) == Status::Complete
            && std::to_integer<unsigned>(header[0]) < 225) {
            unsigned size = 0;
            for (unsigned i = 1; i < 5; ++i)
                size |= std::to_integer<unsigned>(header[i]) << ((i - 1) * 8);
            if (size >= 4096 && size <= 1u << 24 && (size & (size - 1)) == 0)
                result.description = "Possible .lzma header · choose LZMA to confirm";
        }
    }
#else
    (void)source;
    (void)stop;
#endif
    result.add({ 0, 0, Kind::Scope, "Raw bytes", { 0, result.size * 8 } }, limits);
}
} // namespace
std::span<const Descriptor> formats()
{
    static constexpr Descriptor descriptors[] = {
        { Format::Drl, "DRL1", drl, inspectDrl },
#ifdef DACOVIEWER_CODEC
        { Format::Gzip, "gzip", gzipHeader, decodeGzip },
        { Format::Deflate, "DEFLATE", [](std::span<const Byte>) { return false; }, decodeDeflate },
#else
        { Format::Gzip, "gzip", gzipHeader, nullptr },
        { Format::Deflate, "DEFLATE", [](std::span<const Byte>) { return false; }, nullptr },
#endif
#ifdef DACOVIEWER_CODEC
        { Format::Zip, "ZIP / ZIP64",
          [](Prefix p) {
              return starts(p, "PK\003\004") || starts(p, "PK\005\006") || starts(p, "PK\006\006");
          },
          inspectArchive },
        { Format::Qoi, "QOI", [](Prefix p) { return starts(p, "qoif"); }, inspectImage },
        { Format::Png, "PNG", [](Prefix p) { return starts(p, "\211PNG\r\n\032\n"); },
          inspectImage },
        { Format::Gif, "GIF", [](Prefix p) { return starts(p, "GIF87a") || starts(p, "GIF89a"); },
          inspectImage },
        { Format::Tiff, "TIFF / BigTIFF",
          [](Prefix p) {
              return p.size() >= 4
                      && ((starts(p, "II") && p[3] == Byte{ }
                           && (p[2] == Byte{ 42 } || p[2] == Byte{ 43 }))
                          || (starts(p, "MM") && p[2] == Byte{ }
                              && (p[3] == Byte{ 42 } || p[3] == Byte{ 43 })));
          },
          inspectImage },
        { Format::Zstd, "Zstandard",
          [](Prefix p) {
              return starts(p, "\050\265\057\375")
                      || (p.size() >= 4 && (std::to_integer<unsigned>(p[0]) & 240) == 80
                          && starts(p.subspan(1), "\052\115\030"));
          },
          inspectStream },
        { Format::Lzma, "LZMA (.lzma)", manual, inspectStream },
        { Format::RawLzma, "Raw LZMA1", manual, inspectStream },
        { Format::Lzma2, "Raw LZMA2", manual, inspectStream },
        { Format::Xz, "XZ", [](Prefix p) { return starts(p, std::string_view("\3757zXZ\0", 6)); },
          inspectStream },
        { Format::Brotli, "Brotli", manual, inspectStream },
        { Format::Flac, "FLAC", [](Prefix p) { return starts(p, "fLaC"); }, inspectFlac },
        { Format::SevenZip, "7z", [](Prefix p) { return starts(p, "7z\274\257\047\034"); },
          inspectSeven },
        // An embedded ustar marker is weaker than a signature at byte zero.
        { Format::Tar, "TAR / pax",
          [](Prefix p) { return p.size() >= 262 && starts(p.subspan(257), "ustar"); },
          inspectArchive },
        { Format::TarGzip, "TAR + gzip", manual, inspectArchive },
        { Format::TarBzip, "TAR + bzip2", manual, inspectArchive },
#endif
        { Format::Zlib, "zlib", zlibHeader, inspectZlib },
        { Format::Raw, "Raw", [](std::span<const Byte>) { return true; }, raw }
    };
    return descriptors;
}
Status readExact(Source &source, Offset at, std::span<Byte> target, StopToken stop)
{
    if (at > source.size() || target.size() > source.size() - at)
        return Status::Io;
    while (!target.empty()) {
        if (stop.stop_requested())
            return Status::Cancelled;
        auto chunk = target.first(std::min<size_t>(target.size(), 65536));
        auto read = source.read(at, chunk);
        if (read.status == ReadStatus::Pending)
            return Status::Pending;
        if ((read.status != ReadStatus::Short && read.status != ReadStatus::Ready) || !read.count
            || read.count > chunk.size())
            return Status::Io;
        target = target.subspan(read.count);
        at += read.count;
    }
    return Status::Complete;
}

Analysis analyze(Source &source, Format format, const Limits &limits, StopToken stop,
                 Offset generation)
{
    Analysis result;
    result.size = source.size();
    result.generation = generation;
    if (limits.detailFrom > result.size || !bitCount(result.size) || !limits.page
        || !limits.quota) {
        result.fail(Status::Limit, "Unsupported size or work budget");
        return result;
    }
    Byte prefix[262]{ };
    auto data = std::span(prefix).first(size_t(std::min<Offset>(result.size, sizeof prefix)));
    if (auto status = readExact(source, 0, data, stop); status != Status::Complete) {
        result.fail(status,
                    status == Status::Pending             ? "Awaiting input"
                            : status == Status::Cancelled ? "Cancelled"
                                                          : "Probe failed");
        return result;
    }
    if (format != Format::Auto
        && std::ranges::none_of(formats(), [format](auto &d) { return d.format == format; })) {
        result.fail(Status::Unsupported, "Unknown format");
        return result;
    }
    for (auto &entry : formats()) {
        if (format == Format::Auto ? !entry.matches(data) : format != entry.format)
            continue;
        result.format = entry.format;
        if (entry.scan)
            entry.scan(source, result, limits, stop);
        else
            result.fail(Status::Unsupported, "Structure unavailable");
        break;
    }
    if (result.status != Status::Cancelled && result.status != Status::Io
        && result.status != Status::Pending)
        summarize(source, result, limits, stop);
    if (result.qoi && result.status != Status::Complete) {
        result.qoi.reset();
        result.qoiData.reset();
    }
    if (!source.valid()) {
        // The size and every derived count belong to the invalidated file.
        // Leave no pageable extent or verified prefix in the replacement.
        Analysis invalid;
        invalid.generation = generation;
        invalid.format = result.format;
        invalid.fail(Status::Io, "Source changed");
        return invalid;
    }
    return result;
}
} // namespace dacoviewer
