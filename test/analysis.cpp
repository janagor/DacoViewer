#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <dacoviewer/analysis.h>

using namespace dacoviewer;
namespace {
Bytes bytes(std::initializer_list<unsigned char> data)
{
    auto view = std::as_bytes(std::span(data));
    return Bytes(view.begin(), view.end());
}
} // namespace
TEST_CASE("bounded probe with raw fallback")
{
    for (auto data : { Bytes{ }, bytes({ 1 }), bytes({ 'D', 'R', 'L' }) }) {
        Memory source(data);
        auto result = analyze(source);
        CHECK(result.format == Format::Raw);
        CHECK(result.size == data.size());
    }
    Memory damaged(bytes({ 'D', 'R', 'L', '1' }));
    auto result = analyze(damaged);
    CHECK(result.format == Format::Drl);
    CHECK_FALSE(result.diagnostic.empty());
    CHECK(analyze(damaged, Format::Raw).format == Format::Raw);
}

namespace {
Bytes example()
{
    auto data = bytes({ 68, 82, 76, 49, 0, 0,   0, 0,  1,   4,   0,  0,
                        0,  2,  0,  0,  0, 241, 8, 13, 155, 129, 65, 255 });
    data.resize(36);
    return data;
}
Analysis inspect(Bytes data, Limits limits = { })
{
    Memory memory(std::move(data));
    return analyze(memory, Format::Drl, limits);
}
} // namespace
TEST_CASE("DRL1 frame envelope")
{
    auto data = example();
    CHECK(inspect(data).expected == 4);
    for (size_t n = 0; n < data.size(); ++n)
        CHECK(inspect(Bytes(data.begin(), data.begin() + std::ptrdiff_t(n))).status
              == Status::Truncated);
    data[8] = Byte{ 3 };
    CHECK(inspect(data).status == Status::Invalid);
    data[8] = Byte{ 0 };
    CHECK(inspect(data).status == Status::Invalid);
    data[9] = Byte{ 2 };
    CHECK(inspect(data).frames == 1);
    data.erase(data.begin() + 8, data.begin() + 23);
    CHECK(inspect(data).frames == 0);
    data.push_back(Byte{ });
    CHECK(inspect(data).status == Status::Invalid);
}

TEST_CASE("DRL1 data frames require positive bounded wire and plaintext lengths")
{
    for (unsigned tag : { 0u, 1u }) {
        for (auto lengths : { std::pair{ 0u, 0u }, std::pair{ 0u, 2u }, std::pair{ 4u, 0u } }) {
            auto data = example();
            data[8] = Byte(tag);
            data[9] = Byte(lengths.first);
            data[13] = Byte(lengths.second);
            if (!lengths.second)
                data.erase(data.begin() + 21, data.begin() + 23);
            auto result = inspect(data);
            CHECK(result.status == Status::Invalid);
            CHECK(result.verified == 0);
            for (auto &node : result.nodes)
                CHECK_FALSE(node.verified);
        }
    }
    auto expanded = example();
    expanded[9] = Byte{ 1 };
    expanded[21] = Byte{ 0 };
    Limits limits;
    limits.frame = 1;
    auto capped = inspect(expanded, limits);
    CHECK(capped.status == Status::Limit);
    CHECK(capped.frames == 0);
    CHECK(capped.verified == 0);
    CHECK(capped.preview.empty());
}
TEST_CASE("packet bounds and independent detail limit")
{
    for (unsigned code : { 0u, 127u, 128u, 255u }) {
        auto data = example();
        unsigned length = code < 128 ? code + 1 : code - 125;
        data[21] = Byte(code);
        data[9] = Byte(length);
        if (code < 128) {
            data.insert(data.begin() + 23, code, Byte{ 65 });
            data[13] = Byte(length + 1);
        }
        auto result = inspect(data);
        CHECK(result.expected == length);
        CHECK(result.nodes.at(7).output == Range{ 0, length });
        Limits limits;
        limits.records = 1;
        auto tiny = inspect(data, limits);
        CHECK(tiny.expected == length);
        CHECK(tiny.omitted > 0);
        data[9] = Byte(length + 1);
        CHECK(inspect(data).status == Status::Invalid);
        data[9] = Byte(length - 1);
        CHECK(inspect(data).status == Status::Invalid);
    }
    auto data = example();
    data[21] = Byte{ 1 };
    CHECK(inspect(data).status == Status::Invalid);
}

#ifdef DACOVIEWER_CODEC
namespace dacoviewer {
void decodeDrl(Source &, Analysis &, const Limits &, std::stop_token);
}
TEST_CASE("bounded decoder drains and preserves verified prefixes")
{
    auto data = example();
    Limits limits;
    limits.page = 1;
    limits.quota = 1;
    limits.frame = 4;
    limits.output = 4;
    Memory input(data);
    Analysis a;
    decodeDrl(input, a, limits, { });
    CHECK(a.status == Status::Complete);
    CHECK(a.preview == bytes({ 65, 65, 65, 65 }));
    CHECK(a.verified == 4);
    CHECK(a.consumed == 36);
    CHECK(a.validatedFrames == 1);
    limits.output = 3;
    a = { };
    decodeDrl(input, a, limits, { });
    CHECK(a.status == Status::Limit);
    CHECK(a.delivered == 0);
    std::stop_source stop;
    stop.request_stop();
    a = { };
    decodeDrl(input, a, limits, stop.get_token());
    CHECK(a.status == Status::Cancelled);
}
#endif

#ifdef DACOVIEWER_CODEC
namespace dacoviewer {
void reconcile(Analysis &);
}
TEST_CASE("verified packet links require matching structural and decoder counts")
{
    auto data = example();
    Limits limits;
    limits.frame = 4;
    limits.output = 4;
    auto result = inspect(data, limits);
    REQUIRE(result.status == Status::Complete);
    CHECK(result.nodes.at(7).bits == Range{ 168, 184 });
    CHECK(result.nodes.at(7).mapping == Mapping::Exact);
    data[17] ^= Byte{ 1 };
    auto bad = inspect(data, limits);
    CHECK(bad.status == Status::Integrity);
    CHECK(bad.nodes.at(7).mapping != Mapping::Exact);
    CHECK(bad.verified == 0);
    auto two = example();
    two.insert(two.begin() + 23, data.begin() + 8, data.begin() + 23);
    limits.output = 8;
    auto partial = inspect(two, limits);
    CHECK(partial.status == Status::Integrity);
    CHECK(partial.verified == 4);
    CHECK(partial.frames == 2);
    Analysis mismatch;
    mismatch.status = Status::Complete;
    mismatch.size = 4;
    reconcile(mismatch);
    CHECK(mismatch.status == Status::Internal);
}
#endif

#include "worker.h"
#include <fstream>
TEST_CASE("rapid reopen revokes stale results and wakes blocked publishers")
{
    using namespace std::chrono_literals;
    auto path = "worker-test.drl";
    auto data = example();
    std::ofstream(path, std::ios::binary)
            .write(reinterpret_cast<const char *>(data.data()), std::streamsize(data.size()));
    {
        Worker worker;
        for (unsigned i = 1; i < 30; ++i)
            worker.open({ i, path });
        Snapshot snapshot;
        for (unsigned i = 0; i < 500 && !snapshot; ++i) {
            if (auto reply = worker.poll()) {
                if (auto *result = std::get_if<Snapshot>(&*reply))
                    snapshot = *result;
                else
                    CHECK(std::get<PageReply>(*reply).generation == 29);
            }
            std::this_thread::sleep_for(2ms);
        }
        REQUIRE(snapshot);
        CHECK(snapshot->generation == 29);
        for (unsigned i = 0; i < 10; ++i) {
            worker.page(29, 0);
            std::this_thread::sleep_for(2ms);
        }
    }
    std::filesystem::remove(path);
}

TEST_CASE("record batches assemble once and discard interrupted transfers")
{
    using namespace std::chrono_literals;
    Worker worker;
    auto fixture = example();
    Job job{ 1, { }, Format::Drl };
    job.limits.frame = 4;
    job.candidate.assign(fixture.begin(), fixture.begin() + 8);
    for (unsigned i = 0; i < 512; ++i)
        job.candidate.insert(job.candidate.end(), fixture.begin() + 8, fixture.begin() + 23);
    job.candidate.insert(job.candidate.end(), fixture.begin() + 23, fixture.end());
    worker.open(job);
    for (unsigned i = 0; i < 500 && !worker.pendingRecords(); ++i) {
        (void)worker.poll();
        std::this_thread::sleep_for(2ms);
    }
    REQUIRE(worker.pendingRecords() > 0);
    CHECK(worker.pendingRecords() <= 4 * 256);
    worker.cancel();
    CHECK(worker.pendingRecords() == 0);
    job.generation = 2;
    worker.open(std::move(job));
    Snapshot snapshot;
    for (unsigned i = 0; i < 500 && !snapshot; ++i) {
        auto reply = worker.poll();
        if (reply && std::holds_alternative<Snapshot>(*reply))
            snapshot = std::get<Snapshot>(*reply);
        std::this_thread::sleep_for(2ms);
    }
    REQUIRE(snapshot);
    CHECK(snapshot->generation == 2);
    CHECK(snapshot->frames == 512);
    CHECK(snapshot->nodes.size() == 512 * 6 + 7);
    CHECK(snapshot->nodes.back().id == snapshot->nodes.size());
}
#include <random>
TEST_CASE("deterministic bit mutations agree across file and memory sources")
{
    constexpr unsigned seed = 0x44a31u;
    std::mt19937 random(seed);
    auto path = "mutations.bin";
    std::vector<std::pair<Format, Bytes>> cases{ { Format::Drl, example() } };
#ifdef DACOVIEWER_CODEC
    cases.emplace_back(Format::Deflate, bytes({ 0x72, 4, 0x0c, 8, 0 }));
    cases.emplace_back(Format::Zlib, bytes({ 0x78, 0x9c, 0x72, 4, 0x0c, 8, 0, 2, 0x8e, 1, 5 }));
    cases.emplace_back(Format::Gzip, bytes({ 31,   139, 8, 0,   0, 0,  0,   0, 2, 255, 0x72, 4,
                                             0x0c, 8,   0, 241, 8, 13, 155, 4, 0, 0,   0 }));
#endif
    for (auto &[format, original] : cases) {
        for (unsigned bit = 0; bit < original.size() * 8; bit++) {
            auto data = original;
            data[bit / 8] ^= Byte(1u << (bit % 8));
            Limits limits;
            limits.page = 1 + random() % 17;
            limits.frame = 64;
            limits.output = 128;
            std::ofstream(path, std::ios::binary)
                    .write(reinterpret_cast<const char *>(data.data()),
                           std::streamsize(data.size()));
            auto file = openFile(path, 1);
            REQUIRE(file);
            auto actual = analyze(*file, format, limits);
            limits.page = 64;
            Memory memory(data);
            auto reference = analyze(memory, format, limits);
            CAPTURE(format, bit);
            REQUIRE(actual.status == reference.status);
            CHECK(actual.verified <= actual.delivered);
            CHECK(actual.delivered <= limits.output);
            CHECK(actual.preview == reference.preview);
            CHECK(actual.verified == reference.verified);
            for (auto &node : actual.nodes) {
                CHECK(node.bits.begin <= node.bits.end);
                CHECK(node.bits.end <= data.size() * 8);
                if (node.verified)
                    CHECK(node.output.end <= actual.verified);
            }
        }
    }
    std::filesystem::remove(path);
}

#ifdef DACOVIEWER_CODEC
namespace dacoviewer {
void decodeDeflate(Source &, Analysis &, const Limits &, std::stop_token);
}
TEST_CASE("two fixed blocks preserve overlapping match coordinates")
{
    for (size_t page : { 1u, 5u, 32u }) {
        Memory source(bytes({ 0x72, 4, 0x0c, 8, 0 }));
        Analysis result;
        Limits limits;
        limits.page = page;
        decodeDeflate(source, result, limits, { });
        REQUIRE(result.status == Status::Complete);
        CHECK(result.preview == bytes({ 65, 65, 65, 65 }));
        CHECK(result.verified == 0);
        CHECK(result.blocks == 2);
        unsigned packets = 0;
        for (auto &node : result.nodes) {
            if (node.label == "Literal") {
                ++packets;
                CHECK(node.bits == Range{ 3, 11 });
                CHECK(node.output == Range{ 0, 1 });
            }
            if (node.label == "Match") {
                ++packets;
                CHECK(node.bits == Range{ 21, 33 });
                CHECK(node.codeBits == Range{ 21, 28 });
                CHECK(node.distanceBits == Range{ 28, 33 });
                CHECK(node.output == Range{ 1, 4 });
                CHECK(node.dependency == Range{ 0, 3 });
            }
        }
        CHECK(packets == 2);
    }
}
#endif
#ifdef DACOVIEWER_CODEC
TEST_CASE("trace suppression preserves decoded semantics")
{
    for (bool observe : { false, true }) {
        Memory source(bytes({ 0x72, 4, 0x0c, 8, 0 }));
        Analysis result;
        Limits limits;
        limits.page = 1;
        limits.records = 2;
        limits.observe = observe;
        decodeDeflate(source, result, limits, { });
        REQUIRE(result.status == Status::Complete);
        CHECK(result.preview == bytes({ 65, 65, 65, 65 }));
        CHECK(result.verified == 0);
        CHECK(result.consumed == 5);
        CHECK(result.nodes.size() <= 2);
        CHECK(result.firstOmitted == (observe ? 3 : 0));
        CHECK((result.omitted > 0) == observe);
    }
}
#endif
TEST_CASE("zlib hints and manual override")
{
    Memory source(bytes({ 0x78, 0x20 }));
    auto result = analyze(source);
    CHECK(result.format == Format::Zlib);
    CHECK(result.status == Status::Unsupported);
    CHECK(analyze(source, Format::Raw).format == Format::Raw);
    Memory bad(bytes({ 0x78, 0x9d }));
    CHECK(analyze(bad).format == Format::Raw);
    CHECK(analyze(bad, Format::Zlib).status == Status::Invalid);
    Memory shortHeader(bytes({ 0x78 }));
    CHECK(analyze(shortHeader).format == Format::Raw);
    CHECK(analyze(shortHeader, Format::Deflate).format == Format::Deflate);
}
#ifdef DACOVIEWER_CODEC
namespace {
Bytes wrapped()
{
    return bytes({ 0x78, 0x9c, 0x72, 4, 0x0c, 8, 0, 2, 0x8e, 1, 5 });
}
} // namespace
TEST_CASE("zlib checksum and raw DEFLATE expansion caps")
{
    auto data = wrapped();
    Memory source(data);
    Limits limits;
    limits.page = 1;
    limits.output = 4;
    auto valid = analyze(source, Format::Auto, limits);
    REQUIRE(valid.status == Status::Complete);
    CHECK(valid.verified == 4);
    bool exact = false;
    for (const auto &node : valid.nodes)
        if (node.label == "Match")
            exact = node.bits == Range{ 37, 49 };
    CHECK(exact);
    CHECK(valid.preview == bytes({ 65, 65, 65, 65 }));
    limits.output = 3;
    auto capped = analyze(source, Format::Auto, limits);
    CHECK(capped.status == Status::Limit);
    CHECK(capped.delivered == 1);
    limits.output = 4;
    data.back() ^= Byte{ 1 };
    Memory bad(data);
    auto failed = analyze(bad, Format::Auto, limits);
    CHECK(failed.status == Status::Integrity);
    CHECK(failed.delivered == 4);
    CHECK(failed.verified == 0);
    data = wrapped();
    data.push_back(Byte{ 0 });
    Memory extra(data);
    CHECK(analyze(extra).status == Status::Invalid);
    Memory empty(bytes({ 0x78, 0x9c, 3, 0, 0, 0, 0, 1 }));
    CHECK(analyze(empty).status == Status::Complete);
    Memory invalid(bytes({ 7 }));
    CHECK(analyze(invalid, Format::Deflate).status == Status::Invalid);
    Memory stored(bytes({ 1, 1, 0, 254, 255, 42 }));
    CHECK(analyze(stored, Format::Deflate).preview == bytes({ 42 }));
}
#endif
#ifdef DACOVIEWER_CODEC
TEST_CASE("dynamic table widths survive callbacks")
{
    // Generated with Python zlib.compress(b"mixed abc " * 10000).
    Memory source(bytes(
            { 120, 156, 237, 198, 161, 1,   0,   32,  8,   0,   176, 87,  120, 77,  209, 96,  160,
              115, 62,  111, 24,  182, 180, 122, 125, 79,  172, 157, 81,  102, 102, 102, 102, 102,
              102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102,
              102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102,
              102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102,
              102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102,
              102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102,
              102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102,
              102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102,
              102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102,
              102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102,
              102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102,
              102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102,
              102, 246, 217, 6,   81,  35,  74,  201 }));
    auto result = analyze(source);
    CHECK(result.status == Status::Complete);
    CHECK(result.verified == 100000);
    bool widths = false;
    for (auto &node : result.nodes)
        if (node.kind == Kind::Table && !node.widths.empty())
            widths = true;
    CHECK(widths);
}
#endif
#ifdef DACOVIEWER_CODEC
namespace {
Bytes gzipMember()
{
    return bytes({ 31,  139, 8,   30, 0,  0,   0,   0,   2,   255, 2,   0, 65,  66,  110,
                   97,  109, 101, 0,  99, 111, 109, 109, 101, 110, 116, 0, 212, 187, 115,
                   116, 116, 116, 4,  0,  241, 8,   13,  155, 4,   0,   0, 0 });
}
} // namespace
TEST_CASE("gzip optional fields include header terminators")
{
    auto data = gzipMember();
    Memory source(data);
    auto result = analyze(source);
    CHECK(result.format == Format::Gzip);
    REQUIRE(result.status == Status::Complete);
    bool found = false;
    for (auto &node : result.nodes)
        if (node.label == "Filename") {
            found = true;
            CHECK(node.bits == Range{ 112, 152 });
            CHECK(node.text == "name\\x00");
        }
    CHECK(found);
    for (size_t n = 2; n < 29; ++n) {
        Memory partial(Bytes(data.begin(), data.begin() + std::ptrdiff_t(n)));
        CHECK(analyze(partial).status != Status::Complete);
    }
    data[3] = Byte{ 255 };
    Memory bad(data);
    CHECK(analyze(bad).status == Status::Invalid);
}
#endif
#ifdef DACOVIEWER_CODEC
TEST_CASE("gzip member boundaries and verified prefixes")
{
    auto data = gzipMember();
    auto two = data;
    two.insert(two.end(), data.begin(), data.end());
    Limits limits;
    limits.page = 1;
    Memory valid(two);
    auto result = analyze(valid, Format::Auto, limits);
    REQUIRE(result.status == Status::Complete);
    CHECK(result.members == 2);
    CHECK(result.verified == 8);
    limits.output = 7;
    auto capped = analyze(valid, Format::Auto, limits);
    CHECK(capped.status == Status::Limit);
    CHECK(capped.verified == 4);
    for (auto tail : { 4u, 8u }) {
        auto corrupt = two;
        corrupt[corrupt.size() - tail] ^= Byte{ 1 };
        Memory bad(corrupt);
        auto failed = analyze(bad);
        CHECK(failed.status != Status::Complete);
        CHECK(failed.verified == 4);
        CHECK(failed.delivered == 8);
        CHECK(failed.members == 1);
    }
    two.push_back(Byte{ 42 });
    Memory suffix(two);
    CHECK(analyze(suffix).status != Status::Complete);
    Memory empty(bytes({ 31, 139, 8, 0, 0, 0, 0, 0, 2, 255, 3, 0, 0, 0, 0, 0, 0, 0, 0, 0 }));
    CHECK(analyze(empty).status == Status::Complete);
}
#endif
TEST_CASE("disjoint wire populations and entropy")
{
    Histogram histogram;
    CHECK_FALSE(histogram.entropy());
    Bytes uniform;
    for (unsigned i = 0; i < 256; ++i)
        uniform.push_back(Byte(i));
    histogram.add(uniform);
    CHECK(histogram.entropy() == 8.0);
    Limits limits;
    limits.preview = 1;
    auto result = inspect(example(), limits);
    CHECK(result.stats.wire.count == 36);
    CHECK(result.stats.framing == 34 * 8);
    CHECK(result.stats.packet == 16);
    CHECK(result.stats.unknown == 0);
#ifdef DACOVIEWER_CODEC
    CHECK(result.stats.plain.count == 4);
    CHECK(result.stats.plain.entropy() == 0.0);
    CHECK(result.stats.ratio() == 9.0);
    CHECK(result.preview.size() == 1);
#else
    CHECK_FALSE(result.stats.ratio());
#endif
}
TEST_CASE("explicit input budget streams beyond the initial cap")
{
    struct Generated final : Source
    {
        size_t peak = 0;
        Offset size() const override { return (32ULL << 20) + 1; }
        Read read(Offset at, std::span<Byte> target) override
        {
            if (at > size() || target.size() > size() - at)
                return { ReadStatus::Error };
            peak = std::max(peak, target.size());
            std::ranges::fill(target, Byte{ 42 });
            return { ReadStatus::Ready, target.size() };
        }
    } source;
    Limits limits;
    limits.input = source.size();
    auto result = analyze(source, Format::Raw, limits);
    CHECK(result.stats.wire.count == source.size());
    CHECK(source.peak <= 65536);
}
TEST_CASE("bounded replay recovers late packet detail")
{
    auto data = example();
    auto prefix = data;
    data.insert(data.begin() + 23, prefix.begin() + 8, prefix.begin() + 23);
    Limits limits;
    limits.records = 2;
    limits.detailFrom = 36;
    auto replay = inspect(data, limits);
    CHECK(replay.frames == 2);
    CHECK(!replay.restarts.empty());
    bool late = false;
    for (auto &node : replay.nodes)
        if (node.bits == Range{ 288, 304 } && node.output == Range{ 4, 8 })
            late = true;
    CHECK(late);
}
#ifdef DACOVIEWER_CODEC
#  include "encode.h"
TEST_CASE("native encoders verify bounded round trips")
{
    for (auto format : { Format::Drl, Format::Zlib }) {
        for (auto data : { example(), Bytes(1024, Byte{ 42 }), Bytes{ } }) {
            Memory source(data);
            auto candidate = encode(source, format, 256);
            REQUIRE(candidate.status == Status::Complete);
            CHECK(candidate.wire == encode(source, format, 256).wire);
            CHECK(!candidate.wire.empty());
            auto tiny = encode(source, format, 256, { }, 2);
            CHECK(tiny.status != Status::Complete);
            CHECK(tiny.wire.empty());
            CHECK(encode(source, format, 0).status == Status::Limit);
            std::stop_source stop;
            stop.request_stop();
            CHECK(encode(source, format, 32, stop.get_token()).status == Status::Cancelled);
        }
    }
}
#endif

#include "../src/platform/wasm/protocol.h"
TEST_CASE("browser wire protocol preserves wide coordinates and rejects short records")
{
    Node node;
    node.id = 42;
    node.bits = { 9007199254740993ULL, 9007199254740997ULL };
    node.label = "test";
    protocol::Writer writer;
    protocol::record(writer, node);
    Node decoded;
    protocol::Reader reader{ writer.bytes };
    protocol::record(reader, decoded);
    REQUIRE(reader.done());
    CHECK(decoded.bits == node.bits);
    CHECK(decoded.label == node.label);
    writer.bytes.pop_back();
    protocol::Reader shortRead{ writer.bytes };
    protocol::record(shortRead, decoded);
    CHECK_FALSE(shortRead.done());
}

#ifdef __linux__
#  include <sys/stat.h>
TEST_CASE("native worker rejects FIFOs and accepts the next regular file")
{
    using namespace std::chrono_literals;
    const auto path = "worker-pipe.bin";
    REQUIRE(::mkfifo(path, 0600) == 0);
    Worker worker;
    auto receive = [&worker]() -> Snapshot {
        for (unsigned i = 0; i < 500; ++i) {
            auto reply = worker.poll();
            if (reply && std::holds_alternative<Snapshot>(*reply))
                return std::get<Snapshot>(*reply);
            std::this_thread::sleep_for(2ms);
        }
        return { };
    };
    worker.open({ 1, path });
    auto refused = receive();
    std::filesystem::remove(path);
    REQUIRE(refused);
    CHECK(refused->status == Status::Io);
    std::ofstream(path, std::ios::binary) << "hello";
    worker.open({ 2, path });
    auto valid = receive();
    std::filesystem::remove(path);
    REQUIRE(valid);
    CHECK(valid->generation == 2);
    CHECK(valid->status == Status::Structure);
}
#endif

#ifdef DACOVIEWER_CODEC
namespace {
class Fragmented final : public Source
{
public:
    explicit Fragmented(Bytes data) : m_source(std::move(data)) { }
    Offset size() const override { return m_source.size(); }
    Read read(Offset at, std::span<Byte> target) override
    {
        if (at == waitAt && target.size() == waitSize)
            return { waitStatus };
        auto result = m_source.read(at, target.first(std::min<size_t>(1, target.size())));
        if (result.count && result.count < target.size())
            result.status = ReadStatus::Short;
        return result;
    }
    Offset waitAt = UINT64_MAX;
    size_t waitSize = 0;
    ReadStatus waitStatus = ReadStatus::Pending;

private:
    Memory m_source;
};
} // namespace
TEST_CASE("short reads complete fields and encoder input without retrying pending reads")
{
    Fragmented zlib(wrapped());
    CHECK(analyze(zlib).status == Status::Complete);
    zlib.waitAt = 0;
    zlib.waitSize = 2;
    CHECK(analyze(zlib).status == Status::Pending);
    zlib.waitStatus = ReadStatus::Short;
    CHECK(analyze(zlib).status == Status::Io);
    Fragmented gzip(gzipMember());
    auto valid = analyze(gzip);
    REQUIRE(valid.status == Status::Complete);
    CHECK(std::ranges::any_of(valid.nodes,
                              [](const auto &node) { return node.text == "name\\x00"; }));
    gzip.waitAt = 14;
    gzip.waitSize = 5;
    CHECK(analyze(gzip).status == Status::Pending);
    Fragmented plain(example());
    CHECK(encode(plain, Format::Drl, 64).status == Status::Complete);
    plain.waitAt = 1;
    plain.waitSize = plain.size() - 1;
    CHECK(encode(plain, Format::Drl, 64).status == Status::Pending);
}
#endif

#ifdef DACOVIEWER_CODEC
TEST_CASE("terminal stream extents leave unparsed and replayed prefixes unclassified")
{
    Memory incomplete(bytes({ 1, 0xff }));
    auto broken = analyze(incomplete, Format::Deflate);
    REQUIRE(broken.status == Status::Truncated);
    REQUIRE_FALSE(broken.nodes.empty());
    CHECK(broken.nodes.back().kind == Kind::End);
    CHECK(broken.stats.unknown == 8);
    CHECK(broken.stats.framing == 8);
    Memory zlib(wrapped());
    auto valid = analyze(zlib);
    REQUIRE(valid.status == Status::Complete);
    CHECK(std::ranges::any_of(valid.nodes, [](const auto &node) {
        return node.kind == Kind::Integrity && node.output == Range{ 0, 4 }
        && node.mapping == Mapping::Enclosing;
    }));
    Limits limits;
    limits.detailFrom = 7;
    auto replay = analyze(zlib, Format::Auto, limits);
    CHECK(replay.stats.packet == 0);
    CHECK(replay.stats.framing == 32);
    CHECK(replay.stats.unknown == 56);
}
#endif

#ifdef DACOVIEWER_CODEC
TEST_CASE("failed decoder step still delivers earlier verified bytes")
{
    // One whole-file step drains the first verified frame, then finds a
    // malformed END in the same call. No later drain is permitted.
    auto data = example();
    data.back() = Byte{ 1 };
    Limits limits;
    limits.frame = 4;
    limits.page = 65536;
    limits.quota = 128;
    auto result = inspect(data, limits);
    REQUIRE(result.status == Status::Invalid);
    CHECK(result.delivered == 4);
    CHECK(result.verified == 4);
    CHECK(result.preview == Bytes(4, Byte{ 65 }));
    CHECK(result.stats.plain.count == 4);
}
#endif

#ifdef DACOVIEWER_CODEC
TEST_CASE("trace omissions preserve the first skipped sequence through replay and suppression")
{
    Memory wire(wrapped());
    Limits limits;
    limits.records = 3;
    auto fullHeader = analyze(wire, Format::Zlib, limits);
    REQUIRE(fullHeader.status == Status::Complete);
    CHECK(fullHeader.nodes.size() == 3);
    CHECK(fullHeader.firstOmitted == 1);
    CHECK(fullHeader.omitted > 1);

    limits = { };
    limits.detailFrom = 7;
    auto late = analyze(wire, Format::Zlib, limits);
    REQUIRE(late.status == Status::Complete);
    CHECK(late.omitted > 0);
    CHECK(late.firstOmitted == 1);

    limits.detailFrom = 2;
    limits.metadata = sizeof(Node) + 160;
    limits.quota = 1;
    auto tiny = analyze(wire, Format::Zlib, limits);
    REQUIRE(tiny.status == Status::Complete);
    CHECK(tiny.nodes.size() == 1);
    CHECK(tiny.remainingRecords(limits) == 0);
    CHECK(tiny.firstOmitted == 1);
    CHECK(tiny.verified == 4);
    CHECK(tiny.omitted > late.omitted);
}
#endif

#ifdef DACOVIEWER_CODEC
TEST_CASE("literal-heavy encoding reports partial framing after trace suppression")
{
    std::mt19937 random(0x44a31u);
    Bytes data(160 << 10);
    for (auto &byte : data)
        byte = Byte(random() & 127);
    Memory source(std::move(data));
    auto candidate = encode(source, Format::Zlib, 32768);
    REQUIRE(candidate.status == Status::Complete);
    CHECK(candidate.partial);
    CHECK(candidate.unknown > 0);
    CHECK(candidate.framing + candidate.unknown <= candidate.wire.size() * 8);
}
#endif

#ifdef DACOVIEWER_CODEC
TEST_CASE("empty stored packets cannot inherit integrity from a verified prefix")
{
    const auto stored = bytes({ 1, 0, 0, 255, 255 });
    auto checkEmpty = [](const Analysis &result, Offset position) {
        auto packet = std::ranges::find_if(result.nodes, [position](const Node &node) {
            return node.kind == Kind::Packet && node.label == "Stored"
                    && node.output == Range{ position, position };
        });
        REQUIRE(packet != result.nodes.end());
        CHECK_FALSE(packet->verified);
    };

    Memory raw(stored);
    auto unchecked = analyze(raw, Format::Deflate);
    REQUIRE(unchecked.status == Status::Complete);
    CHECK(unchecked.verified == 0);
    checkEmpty(unchecked, 0);

    // Empty Adler-32 is 1. This trailer incorrectly claims zero.
    Memory zlib(bytes({ 0x78, 0x9c, 1, 0, 0, 255, 255, 0, 0, 0, 0 }));
    auto corrupt = analyze(zlib);
    REQUIRE(corrupt.status == Status::Integrity);
    checkEmpty(corrupt, 0);

    // The second gzip member has no output and an invalid CRC32 of 1.
    auto data = gzipMember();
    auto second =
            bytes({ 31, 139, 8, 0, 0, 0, 0, 0, 2, 255, 1, 0, 0, 255, 255, 1, 0, 0, 0, 0, 0, 0, 0 });
    data.insert(data.end(), second.begin(), second.end());
    Memory gzip(std::move(data));
    auto partial = analyze(gzip);
    REQUIRE(partial.status == Status::Integrity);
    REQUIRE(partial.members == 1);
    REQUIRE(partial.verified == 4);
    checkEmpty(partial, 4);
}
#endif

TEST_CASE("a source invalidated after reading discards all derived analysis")
{
    class Changed final : public Source
    {
    public:
        explicit Changed(Bytes data) : m_source(std::move(data)) { }
        Offset size() const override { return m_source.size(); }
        Read read(Offset at, std::span<Byte> target) override
        {
            auto result = m_source.read(at, target);
            m_read |= result.count != 0;
            return result;
        }
        bool valid() const override { return !m_read; }

    private:
        Memory m_source;
        bool m_read = false;
    };

    auto verify = [](Bytes data, Format format) {
        Changed source(std::move(data));
        REQUIRE(source.valid());
        auto result = analyze(source, Format::Auto, { }, { }, 42);
        REQUIRE(result.generation == 42);
        CHECK(result.format == format);
        REQUIRE(result.status == Status::Io);
        CHECK(result.diagnostic == "Source changed");
        CHECK(result.size == 0);
        CHECK(result.nodes.empty());
        CHECK(result.restarts.empty());
        CHECK(result.preview.empty());
        CHECK(result.stats.wire.count == 0);
        CHECK(result.stats.plain.count == 0);
        CHECK(result.stats.framing == 0);
        CHECK(result.stats.packet == 0);
        CHECK(result.stats.unknown == 0);
        CHECK(result.frames == 0);
        CHECK(result.expected == 0);
        CHECK(result.validatedFrames == 0);
        CHECK(result.members == 0);
        CHECK(result.blocks == 0);
        CHECK(result.consumed == 0);
        CHECK(result.logicalBits == 0);
        CHECK(result.reserved == 0);
        CHECK(result.decoded == 0);
        CHECK(result.delivered == 0);
        CHECK(result.verified == 0);
    };
    verify(example(), Format::Drl);
#ifdef DACOVIEWER_CODEC
    verify(gzipMember(), Format::Gzip);
#endif
}
TEST_CASE("PNG worker messages keep query identity and physical range precision")
{
    PngQuery q;
    q.generation = 1ULL << 48;
    q.run = q.generation + 1;
    q.request = UINT64_MAX - 1;
    q.locate = Locate::FileBit;
    q.at = (1ULL << 55) + 3;
    protocol::Writer request;
    protocol::query(request, q);
    protocol::Reader in{ request.bytes };
    PngQuery read;
    protocol::query(in, read);
    CHECK(in.done());
    CHECK(read == q);
    PngReply reply;
    reply.request = q.request;
    reply.neighborhood[12] = { 0xabcd, 0xabcdef10 };
    reply.neighborhood[12].channels[2] = 65534;
    reply.pixelBytes.resize(8);
    reply.pixelBytes.back().producer.bits = { q.at, q.at + 3 };
    reply.channels[1] = 12345;
    reply.eob = { q.at, "101", { { q.at, q.at + 3 } } };
    reply.fragments = { { q.at, q.at + 3 }, { q.at + 99, q.at + 103 } };
    protocol::Writer output;
    protocol::pngReply(output, reply);
    protocol::Reader packet{ output.bytes };
    PngReply decoded;
    protocol::pngReply(packet, decoded);
    CHECK(packet.done());
    CHECK(decoded.request == q.request);
    CHECK(decoded.neighborhood[12].sample == 0xabcd);
    CHECK(decoded.neighborhood[12].channels[2] == 65534);
    REQUIRE(decoded.pixelBytes.size() == 8);
    CHECK(decoded.pixelBytes.back().producer.bits == Range{ q.at, q.at + 3 });
    CHECK(decoded.channels[1] == 12345);
    CHECK(decoded.eob.fragments == reply.eob.fragments);
    CHECK(decoded.eob.begin == q.at);
    CHECK(decoded.eob.bits == "101");
    CHECK(decoded.fragments == reply.fragments);
    output.bytes.pop_back();
    protocol::Reader truncated{ output.bytes };
    protocol::pngReply(truncated, decoded);
    CHECK_FALSE(truncated.done());
}
