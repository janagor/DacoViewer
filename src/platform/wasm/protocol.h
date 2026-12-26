#ifndef DACOVIEWER_PROTOCOL_H
#define DACOVIEWER_PROTOCOL_H
#include <dacoviewer/analysis.h>
#include <cstring>
#include <type_traits>

// Both endpoints are compiled for the same little-endian wasm32 target.
namespace dacoviewer::protocol {
constexpr size_t maxBytes = 65536;
constexpr unsigned batchSize = 32;
enum class Type : uint8_t { Header, Records, Preview, Complete, Page };
struct Writer
{
    Bytes bytes;
    void raw(const void *p, size_t n)
    {
        if (n) {
            auto b = static_cast<const Byte *>(p);
            bytes.insert(bytes.end(), b, b + n);
        }
    }
    template <typename T>
    void scalar(const T &v)
    {
        static_assert(std::is_arithmetic_v<T> || std::is_enum_v<T>);
        raw(&v, sizeof(v));
    }
    template <typename... Ts>
    void operator()(const Ts &...values)
    {
        (scalar(values), ...);
    }
    template <typename T>
    void string(const T &value)
    {
        scalar(uint32_t(value.size()));
        raw(value.data(), value.size());
    }
};
struct Reader
{
    std::span<const Byte> bytes;
    bool ok = true;
    template <typename T>
    void scalar(T &v)
    {
        static_assert(std::is_arithmetic_v<T> || std::is_enum_v<T>);
        if (bytes.size() < sizeof(v)) {
            ok = false;
            return;
        }
        std::memcpy(&v, bytes.data(), sizeof(v));
        bytes = bytes.subspan(sizeof(v));
    }
    template <typename... Ts>
    void operator()(Ts &...values)
    {
        (scalar(values), ...);
    }
    template <typename T>
    void string(T &value)
    {
        uint32_t size = 0;
        scalar(size);
        if (size > (std::is_same_v<T, Bytes> ? 112 * 112 * 4 : 512) || size > bytes.size()) {
            ok = false;
            return;
        }
        value.resize(size);
        if (size)
            std::memcpy(value.data(), bytes.data(), size);
        bytes = bytes.subspan(size);
    }
    bool done() const { return ok && bytes.empty(); }
};
template <typename IO>
void header(IO &io, Analysis &a)
{
    io(a.size, a.format, a.status, a.omitted, a.firstOmitted, a.frames, a.expected, a.consumed,
       a.logicalBits, a.reserved, a.decoded, a.delivered, a.verified, a.validatedFrames, a.blocks,
       a.members, a.code, a.field);
    io(a.unit, a.width, a.height, a.thumbWidth, a.thumbHeight);
    io.string(a.description);
    io.string(a.thumbnail);
    io.string(a.diagnostic);
    Offset error = a.errorBit.value_or(UINT64_MAX);
    io(error);
    if (error != UINT64_MAX)
        a.errorBit = error;
    io(a.stats.framing, a.stats.packet, a.stats.unknown);
    for (auto *h : { &a.stats.wire, &a.stats.plain }) {
        io(h->count);
        for (auto &value : h->frequency)
            io(value);
    }
}
template <typename IO>
void record(IO &io, Node &n)
{
    uint8_t verified = n.verified;
    io(n.id, n.parent, n.kind, n.bits.begin, n.bits.end, n.value, n.output.begin, n.output.end,
       n.order, n.mapping, verified, n.sequence, n.member, n.block, n.dependency.begin,
       n.dependency.end, n.codeBits.begin, n.codeBits.end, n.distanceBits.begin,
       n.distanceBits.end);
    n.verified = verified == 1;
    io.string(n.label);
    io.string(n.text);
    io.string(n.widths);
}
} // namespace dacoviewer::protocol
#endif
