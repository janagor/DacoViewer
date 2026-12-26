#include <dacoviewer/analysis.h>
#include <algorithm>
#include <cstring>

namespace dacoviewer {
void scanDrl(Source &, Analysis &, const Limits &, std::stop_token);
void summarize(Source &, Analysis &, const Limits &, std::stop_token);
#ifdef DACOVIEWER_CODEC
void decodeDrl(Source &, Analysis &, const Limits &, std::stop_token);
void decodeZlib(Source &, Analysis &, const Limits &, std::stop_token);
void decodeGzip(Source &, Analysis &, const Limits &, std::stop_token);
void decodeDeflate(Source &, Analysis &, const Limits &, std::stop_token);
void reconcile(Analysis &a)
{
    if (a.status == Status::Complete
        && (a.expected != a.delivered || a.delivered != a.verified || a.validatedFrames != a.frames
            || a.consumed != a.size)) {
        a.verified = 0;
        return a.fail(Status::Internal, "Decoder and structural index disagree");
    }
    for (auto &node : a.nodes) {
        if (node.kind == Kind::Packet && node.output.end <= a.verified) {
            node.mapping = Mapping::Exact;
            node.verified = true;
        }
    }
}
#endif
void inspectDrl(Source &source, Analysis &a, const Limits &limits, std::stop_token stop)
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
Offset Analysis::add(Node node, const Limits &limits)
{
    if (limits.detailFrom && node.bits.end <= *bitCount(limits.detailFrom)) {
        ++omitted;
        return 0;
    }
    if (nodes.size() >= limits.records
        || extraMetadata + node.widths.size() + node.text.size() > limits.metadata
        || nodes.size() >= (limits.metadata - extraMetadata - node.widths.size() - node.text.size())
                        / (sizeof(Node) + 160)) {
        ++omitted;
        return 0;
    }
    extraMetadata += node.widths.size() + node.text.size();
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
bool zlibHeader(std::span<const Byte> bytes)
{
    if (bytes.size() < 2)
        return false;
    auto cmf = std::to_integer<unsigned>(bytes[0]), flags = std::to_integer<unsigned>(bytes[1]);
    return (cmf & 15) == 8 && cmf < 128 && (cmf * 256 + flags) % 31 == 0;
}
void inspectZlib(Source &source, Analysis &a, const Limits &limits,
                 [[maybe_unused]] std::stop_token stop)
{
    Byte header[2]{ };
    if (source.size() < 2)
        return a.fail(Status::Truncated, "Incomplete zlib header");
    if (source.read(0, header).status != ReadStatus::Ready)
        return a.fail(Status::Io, "Header read failed");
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
void raw(Source &, Analysis &result, const Limits &limits, std::stop_token)
{
    result.add({ 0, 0, Kind::Scope, "Raw bytes", { 0, result.size * 8 } }, limits);
}
} // namespace
std::span<const Descriptor> formats()
{
    static constexpr Descriptor descriptors[] = {
        { Format::Drl, "DRL1", drl, inspectDrl },
        { Format::Zlib, "zlib", zlibHeader, inspectZlib },
#ifdef DACOVIEWER_CODEC
        { Format::Gzip, "gzip", gzipHeader, decodeGzip },
        { Format::Deflate, "DEFLATE", [](std::span<const Byte>) { return false; }, decodeDeflate },
#else
        { Format::Gzip, "gzip", gzipHeader, nullptr },
        { Format::Deflate, "DEFLATE", [](std::span<const Byte>) { return false; }, nullptr },
#endif
        { Format::Raw, "Raw", [](std::span<const Byte>) { return true; }, raw }
    };
    return descriptors;
}
Analysis analyze(Source &source, Format format, const Limits &limits, std::stop_token stop,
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
    Byte prefix[64]{ };
    auto data = std::span(prefix).first(size_t(std::min<Offset>(result.size, 64)));
    size_t count = 0;
    while (count < data.size()) {
        if (stop.stop_requested()) {
            result.fail(Status::Cancelled, "Cancelled");
            return result;
        }
        auto read = source.read(count, data.subspan(count));
        if (read.status == ReadStatus::Pending) {
            result.fail(Status::Pending, "Awaiting input");
            return result;
        }
        if (read.status == ReadStatus::Error || !read.count || read.count > data.size() - count) {
            result.fail(Status::Io, "Probe failed");
            return result;
        }
        count += read.count;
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
    if (!source.valid()) {
        result.verified = 0;
        result.preview.clear();
        result.nodes.clear();
        result.fail(Status::Io, "Source changed");
    }
    return result;
}
} // namespace dacoviewer
