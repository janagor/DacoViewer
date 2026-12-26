#include <dacoviewer/analysis.h>
#include <algorithm>
#include <cstring>

namespace dacoviewer {
void scanDrl(Source &, Analysis &, const Limits &, std::stop_token);
Offset Analysis::add(Node node, const Limits &limits)
{
    if (nodes.size() >= limits.records || nodes.size() >= limits.metadata / (sizeof(Node) + 128)) {
        ++omitted;
        return 0;
    }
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
        { Format::Drl, "DRL1", drl, scanDrl },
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
    if (!bitCount(result.size) || !limits.page || !limits.quota) {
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
    if (!source.valid())
        result.fail(Status::Io, "Source changed");
    return result;
}
} // namespace dacoviewer
