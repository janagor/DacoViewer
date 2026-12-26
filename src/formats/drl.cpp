#include <dacoviewer/analysis.h>
#include <algorithm>
#include <cstring>

namespace dacoviewer {
namespace {
struct Reader
{
    Source &source;
    Analysis &result;
    const Limits &limits;
    StopToken stop;
    Bytes page;
    Offset base = 0;
    size_t available = 0;

    bool covers(Offset pos, Offset size)
    {
        if (stop.stop_requested()) {
            result.fail(Status::Cancelled, "Cancelled");
            return false;
        }
        if (pos > limits.input || size > limits.input - pos) {
            result.fail(Status::Limit, "Input budget reached", pos * 8);
            return false;
        }
        if (pos > source.size() || size > source.size() - pos) {
            result.fail(Status::Truncated, "Truncated DRL1 archive", source.size() * 8);
            return false;
        }
        return true;
    }
    bool take(Offset pos, std::span<Byte> target)
    {
        if (!covers(pos, target.size()))
            return false;
        while (!target.empty()) {
            if (pos < base || pos - base >= available) {
                base = pos;
                const auto count =
                        std::min<Offset>(page.size(), std::min(source.size(), limits.input) - pos);
                auto read = source.read(pos, std::span(page).first(size_t(count)));
                if (!read.count || read.count > count || read.status == ReadStatus::Error
                    || read.status == ReadStatus::Pending) {
                    result.fail(read.status == ReadStatus::Pending ? Status::Pending : Status::Io,
                                "Read failed", pos * 8);
                    return false;
                }
                available = read.count;
            }
            auto at = size_t(pos - base);
            auto count = std::min(available - at, target.size());
            std::copy_n(page.data() + at, count, target.data());
            pos += count;
            target = target.subspan(count);
        }
        return true;
    }
};
Offset little(const Byte *bytes)
{
    Offset value = 0;
    for (unsigned i = 0; i < 4; i++)
        value |= std::to_integer<Offset>(bytes[i]) << (8 * i);
    return value;
}
} // namespace
void scanDrl(Source &source, Analysis &result, const Limits &limits, StopToken stop)
{
    Reader reader{ source, result, limits, stop, Bytes(std::min<size_t>(limits.page, 65536)) };
    Byte header[13]{ };
    if (!reader.take(0, std::span(header).first(8)))
        return;
    if (std::memcmp(header, "DRL1", 4) != 0)
        return result.fail(Status::Invalid, "Expected DRL1", 0);
    result.add({ 0, 0, Kind::Field, "Signature", { 0, 32 } }, limits);
    result.add({ 0, 0, Kind::Field, "Reserved", { 32, 64 }, little(header + 4) }, limits);
    if (little(header + 4))
        return result.fail(Status::Invalid, "Nonzero reserved bytes", 32);
    result.stats.framing = 64;
    Offset pos = 8;
    for (;;) {
        if (!reader.take(pos, header))
            return;
        auto tag = std::to_integer<unsigned>(header[0]);
        auto plain = little(header + 1), payload = little(header + 5), crc = little(header + 9);
        auto body = pos + 13;
        result.stats.framing += 13 * 8;
        auto frame = result.add({ 0,
                                  0,
                                  Kind::Scope,
                                  tag == 255         ? "END"
                                          : tag == 0 ? "RAW frame"
                                                     : "RLE frame",
                                  { pos * 8, (body + std::min(payload, source.size() - body)) * 8 },
                                  result.frames + 1 },
                                limits);
        result.add({ 0, frame, Kind::Field, "Tag", { pos * 8, pos * 8 + 8 }, tag }, limits);
        result.add({ 0, frame, Kind::Field, "Plain size", { pos * 8 + 8, pos * 8 + 40 }, plain },
                   limits);
        result.add(
                { 0, frame, Kind::Field, "Payload size", { pos * 8 + 40, pos * 8 + 72 }, payload },
                limits);
        result.add({ 0, frame, Kind::Integrity, "CRC32", { pos * 8 + 72, body * 8 }, crc }, limits);
        if (tag == 255) {
            if (plain || payload || crc || body != source.size())
                result.fail(Status::Invalid, "Invalid END or trailing bytes", pos * 8);
            return;
        }
        if (tag > 1 || !plain || !payload || (tag == 0 && payload != plain))
            return result.fail(Status::Invalid, "Invalid frame tag or length", pos * 8);
        if (plain > limits.frame || payload > limits.frame
            || plain > limits.output - result.expected)
            return result.fail(Status::Limit, "Frame or output budget reached", pos * 8 + 8);
        if (!reader.covers(body, payload))
            return;
        auto cursor = body;
        auto produced = result.expected;
        const auto end = body + payload;
        if (!tag) {
            result.add({ 0,
                         frame,
                         Kind::Packet,
                         "RAW",
                         { body * 8, end * 8 },
                         plain,
                         { produced, produced + plain },
                         Order::Msb,
                         Mapping::Enclosing },
                       limits);
        } else {
            while (cursor < end) {
                Byte control{ };
                if (!reader.take(cursor, { &control, 1 }))
                    return;
                auto code = std::to_integer<unsigned>(control);
                auto literal = code < 128;
                auto length = literal ? code + 1 : code - 125;
                auto wire = literal ? length + 1 : 2;
                if (wire > end - cursor || length > result.expected + plain - produced)
                    return result.fail(Status::Invalid, "Packet exceeds frame", cursor * 8);
                result.add({ 0,
                             frame,
                             Kind::Packet,
                             literal ? "Literal" : "Repeat",
                             { cursor * 8, (cursor + wire) * 8 },
                             code,
                             { produced, produced + length },
                             Order::Msb,
                             Mapping::Enclosing },
                           limits);
                produced += length;
                cursor += wire;
            }
            if (produced != result.expected + plain)
                return result.fail(Status::Invalid, "Incomplete frame output", end * 8);
        }
        result.stats.packet += payload * 8;
        if (result.frames % 64 == 0 && result.restarts.size() < 4096
            && (result.nodes.size() + 1) * (sizeof(Node) + 160) + result.extraMetadata + 32
                    <= limits.metadata) {
            result.restarts.push_back({ pos, result.expected });
            result.extraMetadata += 32;
        }
        ++result.frames;
        result.expected += plain;
        pos = body + payload;
    }
}
} // namespace dacoviewer
