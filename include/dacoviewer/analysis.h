#ifndef DACOVIEWER_ANALYSIS_H
#define DACOVIEWER_ANALYSIS_H
#include <dacoviewer/cursor.h>
#include <deque>
#include <memory>
#include <array>
#include <dacoviewer/stop.h>
#include <string>
#include <string_view>

namespace dacoviewer {
enum class Format {
    Auto,
    Raw,
    Drl,
    Zlib,
    Deflate,
    Gzip,
    Zip,
    Tar,
    TarGzip,
    TarBzip,
    Qoi,
    Png,
    Gif,
    Tiff,
    Zstd,
    Lzma,
    RawLzma,
    Lzma2,
    Xz,
    Brotli,
    Flac,
    SevenZip
};
enum class Status {
    Complete,
    Structure,
    Cancelled,
    Unsupported,
    Truncated,
    Invalid,
    Integrity,
    Limit,
    Io,
    Pending,
    Internal
};
enum class Mapping { Unavailable, Enclosing, Exact };
enum class Kind { Scope, Field, Packet, Integrity, Table, End, Unit };
struct Histogram
{
    std::array<Offset, 256> frequency{ };
    Offset count = 0;
    void add(std::span<const Byte> bytes);
    std::optional<double> entropy() const;
};
struct Statistics
{
    Histogram wire, plain;
    Offset framing = 0, packet = 0, unknown = 0;
    std::optional<double> ratio() const;
};

struct Range
{
    Offset begin = 0, end = 0;
    bool contains(Offset at) const { return begin <= at && at < end; }
    Offset length() const { return end - begin; }
    bool operator==(const Range &) const = default;
};

struct Node
{
    Offset id = 0, parent = 0;
    Kind kind = Kind::Field;
    std::string label;
    Range bits;
    Offset value = 0;
    Range output{ };
    Order order = Order::Msb;
    Mapping mapping = Mapping::Unavailable;
    bool verified = false;
    Offset sequence = 0, member = 0, block = 0;
    Range dependency{ }, codeBits{ }, distanceBits{ };
    std::vector<uint8_t> widths{ };
    std::string text{ };
};

struct QoiData;
struct QoiSummary;
struct PngData;
struct PngSummary;
struct PngTrace;
struct Limits
{
    Offset input = 32ULL << 20, output = 64ULL << 20;
    size_t frame = 16 << 20, preview = 1 << 20, records = 100000, metadata = 32 << 20;
    size_t page = 65536;
    unsigned quota = 128;
    bool observe = true;
    Offset detailFrom = 0;
    // One-based selection request. Zero lists archives without extracting.
    unsigned unit = 0;
    unsigned dictionary = 0, lc = 3, lp = 0, pb = 2;
    Offset rawSize = UINT64_MAX;
    PngTrace *pngTrace = nullptr; // Internal, synchronous IDAT observer.
};

struct Analysis
{
    Offset generation = 0, size = 0;
    Format format = Format::Raw;
    Status status = Status::Structure;
    std::string diagnostic;
    unsigned unit = 0;
    std::string description;
    unsigned width = 0, height = 0, thumbWidth = 0, thumbHeight = 0;
    Bytes thumbnail;
    std::shared_ptr<PngSummary> png;
    std::shared_ptr<QoiSummary> qoi;
    // Private to the analyzing worker. Never sent to a GUI snapshot.
    std::shared_ptr<PngData> pngData;
    std::shared_ptr<QoiData> qoiData;
    double encodingMs = 0;
    std::optional<Offset> errorBit;
    std::deque<Node> nodes;
    struct Restart
    {
        Offset wire, plain;
    };
    std::vector<Restart> restarts;
    Offset extraMetadata = 0;
    Offset firstOmitted = 0, omitted = 0, frames = 0, expected = 0;
    Bytes preview;
    Statistics stats;
    Offset consumed = 0, logicalBits = 0, reserved = 0, decoded = 0, delivered = 0, verified = 0;
    Offset validatedFrames = 0, blocks = 0, members = 0;
    int code = 0, field = 0;
    // The owning worker may retry the trace against a retained parent.
    bool childReadFailed = false;
    size_t remainingMetadata(const Limits &limits) const;
    size_t remainingRecords(const Limits &limits, size_t extra = 0) const;
    void omit(Offset sequence, Offset count = 1);
    Offset add(Node node, const Limits &limits);
    void fail(Status reason, std::string message, std::optional<Offset> bit = { });
};
struct Descriptor
{
    Format format;
    std::string_view name;
    bool (*matches)(std::span<const Byte>);
    void (*scan)(Source &, Analysis &, const Limits &, StopToken);
};
std::span<const Descriptor> formats();
/*! Fill caller-owned target, retrying short reads up to target.size() times.
    Stop on Pending so the caller can reschedule without spinning. */
Status readExact(Source &source, Offset at, std::span<Byte> target, StopToken stop = { });
Analysis analyze(Source &source, Format format = Format::Auto, const Limits &limits = { },
                 StopToken stop = { }, Offset generation = 1);
} // namespace dacoviewer
#endif
