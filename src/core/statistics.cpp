#include <dacoviewer/analysis.h>
#include <algorithm>
#include <cmath>

namespace dacoviewer {
void Histogram::add(std::span<const Byte> bytes)
{
    for (auto byte : bytes)
        ++frequency[std::to_integer<unsigned>(byte)];
    count += bytes.size();
}
std::optional<double> Histogram::entropy() const
{
    if (!count)
        return { };
    double entropy = 0;
    for (auto n : frequency)
        if (n) {
            auto fraction = double(n) / double(count);
            entropy -= fraction * std::log2(fraction);
        }
    return entropy;
}
std::optional<double> Statistics::ratio() const
{
    if (!plain.count)
        return { };
    return double(wire.count) / double(plain.count);
}
void summarize(Source &source, Analysis &a, const Limits &limits, StopToken stop)
{
    auto &stats = a.stats;
    auto total = std::min(source.size(), limits.input);
    Bytes data(std::min<size_t>(limits.page, 65536));
    while (stats.wire.count < total) {
        if (stop.stop_requested())
            return a.fail(Status::Cancelled, "Cancelled");
        auto size = std::min<Offset>(total - stats.wire.count, data.size());
        auto read = source.read(stats.wire.count, std::span(data).first(size_t(size)));
        if (read.status == ReadStatus::Pending)
            return a.fail(Status::Pending, "Awaiting input");
        if (!read.count || read.count > size || read.status == ReadStatus::Error)
            return a.fail(Status::Io, "Statistics read failed");
        stats.wire.add(std::span(data).first(read.count));
    }
    if (a.qoi) {
        // The complete scan counts packets even after tree retention stops.
        stats.framing = 8 * (14 + 8);
        stats.packet = total * 8 - stats.framing;
    } else if (a.format != Format::Drl) {
        Offset last = 0;
        for (const auto &n : a.nodes) {
            // Sequence numbers identify proven DEFLATE events (including
            // fragments). QOI packet spans follow directly from the opcode.
            // Exclude synthetic fields and overlapping structural scopes.
            const bool opcode = a.format == Format::Qoi && n.kind == Kind::Packet;
            if ((!opcode && !n.sequence) || !n.bits.length()
                || (n.kind != Kind::Field && n.kind != Kind::Packet && n.kind != Kind::Integrity))
                continue;
            auto start = std::max(last, n.bits.begin), end = std::min(total * 8, n.bits.end);
            if (start >= end)
                continue;
            (n.kind == Kind::Packet ? stats.packet : stats.framing) += end - start;
            last = end;
        }
    }
    stats.unknown = total * 8 - stats.framing - stats.packet;
}
} // namespace dacoviewer
