#include <dacoviewer/png.h>
#include "vectors.h"
#include "worker.h"
#include "sparse.h"
#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <thread>
using namespace dacoviewer;
TEST_CASE("Archive selection is ordinal and checks the chosen payload")
{
    for (auto name : { "wide.zip", "two.zip" }) {
        auto wire = vectorBytes(name);
        Memory file(wire);
        auto index = analyze(file);
        REQUIRE(index.format == Format::Zip);
        REQUIRE(index.status == Status::Structure);
        CHECK(index.delivered == 0);
        Limits limits;
        limits.unit = 2;
        auto second = analyze(file, Format::Auto, limits);
        INFO(second.diagnostic);
        REQUIRE(second.status == Status::Complete);
        CHECK(second.verified == 4);
        CHECK(second.preview == Bytes{ Byte{ 'A' }, Byte{ 'B' }, Byte{ 'C' }, Byte{ 'D' } });
        CHECK(std::ranges::any_of(second.nodes, [](auto &n) {
            return n.kind == Kind::Packet && n.bits.begin >= 73 * 8;
        }));
        wire[35] ^= Byte{ 1 };
        Memory bad(wire);
        CHECK(analyze(bad, Format::Auto, limits).status == Status::Complete);
        limits.unit = 1;
        CHECK(analyze(bad, Format::Auto, limits).status == Status::Integrity);
    }
}
TEST_CASE("TAR uses effective pax names and excludes padding")
{
    Memory file(vectorBytes("sample.tar"));
    Limits limits;
    limits.unit = 1;
    auto first = analyze(file, Format::Auto, limits);
    INFO(first.diagnostic);
    REQUIRE(first.status == Status::Complete);
    CHECK(first.verified == 0);
    CHECK(first.preview.size() == 4);
    CHECK(std::ranges::any_of(first.nodes,
                              [](auto &n) { return n.label == "Padding" && n.value == 508; }));
}
TEST_CASE("Image previews are independent of retained sample bytes")
{
    for (auto image : { "sample.qoi", "split.png", "sample.gif", "sample.tif" }) {
        INFO(image);
        auto bytes = vectorBytes(image);
        Memory file(bytes);
        Limits l;
        l.preview = 1;
        auto a = analyze(file, Format::Auto, l);
        REQUIRE(a.status == Status::Complete);
        CHECK(a.preview.size() == 1);
        CHECK(a.thumbnail.size() == 8);
        CHECK(a.thumbnail[0] == Byte{ 255 });
        if (a.format == Format::Gif || a.format == Format::Tiff) {
            l.unit = 2;
            auto second = analyze(file, Format::Auto, l);
            REQUIRE(second.status == Status::Complete);
            CHECK(second.thumbnail[0] == Byte{ 0 });
            CHECK(second.thumbnail[1] == Byte{ 255 });
        }
        bytes.resize(15);
        Memory truncated(bytes);
        CHECK(analyze(truncated).status != Status::Complete);
    }
}
TEST_CASE("PNG child trace excludes chunk CRCs and never maps filtered output to pixels")
{
    Memory input(vectorBytes("split.png"));
    auto image = analyze(input);
    REQUIRE(image.status == Status::Complete);
    for (const auto &n : image.nodes)
        if (n.kind == Kind::Packet) {
            CHECK(n.output.length() == 0);
            CHECK(n.bits.begin >= 54 * 8);
        }
}
TEST_CASE("Raw LZMA needs explicit properties and does not become verified")
{
    for (auto raw : { Format::RawLzma, Format::Lzma2 }) {
        Memory source(vectorBytes(raw == Format::RawLzma ? "raw1" : "raw2"));
        CHECK(analyze(source, raw).status == Status::Limit);
        Limits limits;
        limits.dictionary = 4096;
        auto result = analyze(source, raw, limits);
        REQUIRE(result.status == Status::Complete);
        CHECK(result.verified == 0);
        CHECK(result.preview == Bytes{ Byte{ 'A' }, Byte{ 'B' }, Byte{ 'C' }, Byte{ 'D' } });
        limits.dictionary = UINT32_MAX;
        CHECK(analyze(source, raw, limits).status == Status::Limit);
    }
    Memory alone(vectorBytes("sample.lzma"));
    CHECK(analyze(alone).format == Format::Raw);
    Memory brotli(vectorBytes("sample.br"));
    CHECK(analyze(brotli).format != Format::Brotli);
}
TEST_CASE("Concatenation and skippable metadata do not change output checks")
{
    for (auto name : { "sample.zst", "sample.xz" }) {
        auto first = vectorBytes(name);
        Bytes wire = first;
        if (wire.size() == 17) {
            for (auto c : { 0x50, 0x2a, 0x4d, 0x18, 1, 0, 0, 0, 0x41 })
                wire.push_back(Byte(c));
        } else
            wire.resize(wire.size() + 4);
        wire.insert(wire.end(), first.begin(), first.end());
        Memory source(wire);
        auto result = analyze(source);
        REQUIRE(result.status == Status::Complete);
        CHECK(result.verified == 8);
        CHECK(result.preview.size() == 8);
        wire.back() ^= Byte{ 1 };
        Memory damaged(wire);
        CHECK(analyze(damaged).status != Status::Complete);
    }
}
TEST_CASE("FLAC preserves signed PCM and distinguishes frame CRC and stream MD5")
{
    auto wire = vectorBytes("sample.flac");
    Memory input(wire);
    auto a = analyze(input);
    REQUIRE(a.status == Status::Complete);
    CHECK(a.preview
          == Bytes{ Byte{ 0 }, Byte{ 128 }, Byte{ 0 }, Byte{ 0 }, Byte{ 255 }, Byte{ 127 },
                    Byte{ 1 }, Byte{ 0 } });
    CHECK(a.description.find("MD5 absent") != std::string::npos);
    CHECK(!a.thumbnail.empty());
    wire[26] ^= Byte{ 1 };
    Memory invalidDigest(wire);
    auto badMd5 = analyze(invalidDigest);
    CHECK(badMd5.status == Status::Integrity);
    CHECK(badMd5.diagnostic == "FLAC stream MD5 mismatch");
    CHECK(badMd5.description.find("CRC-checked frames 1 · MD5 failed") != std::string::npos);
    CHECK(badMd5.validatedFrames == 1);
    CHECK(badMd5.verified == 8);
    // Independent digest of the eight signed PCM bytes above.
    unsigned char digest[] = { 0xeb, 0x9e, 0x30, 0x80, 0x88, 0x7f, 0x3d, 0x0d,
                               0xe0, 0xf3, 0x79, 0x7c, 0x90, 0x7c, 0x57, 0x58 };
    for (size_t i = 0; i < std::size(digest); ++i)
        wire[26 + i] = Byte(digest[i]);
    Memory validDigest(wire);
    CHECK(analyze(validDigest).description.find("MD5 passed") != std::string::npos);
    wire.back() ^= Byte{ 1 };
    Memory corrupt(wire);
    auto badCrc = analyze(corrupt);
    CHECK(badCrc.status == Status::Integrity);
    CHECK(badCrc.diagnostic == "FLAC frame CRC mismatch");
    CHECK(badCrc.description.find("MD5 pending") != std::string::npos);
    CHECK(badCrc.verified == 0);
    CHECK(badCrc.validatedFrames == 0);
    wire[92] ^= Byte{ 1 };
    Memory corruptHeader(wire);
    CHECK(analyze(corruptHeader).diagnostic == "FLAC frame header CRC mismatch");
}
TEST_CASE("Solid 7z verifies the selected member without reporting exact file spans")
{
    auto wire = vectorBytes("sample.7z");
    Memory input(wire);
    Limits limits;
    limits.unit = 2;
    auto a = analyze(input, Format::Auto, limits);
    REQUIRE(a.status == Status::Complete);
    CHECK(a.preview == Bytes{ Byte{ 'A' }, Byte{ 'B' }, Byte{ 'C' }, Byte{ 'D' } });
    CHECK(a.verified == 4);
    CHECK(std::ranges::any_of(a.nodes, [](auto &n) {
        return n.kind == Kind::Unit && n.value == 2 && n.mapping == Mapping::Enclosing
                && n.text.find("solid") != std::string::npos;
    }));
    limits.output = 5;
    CHECK(analyze(input, Format::Auto, limits).status == Status::Limit);
    wire[8] ^= Byte{ 1 };
    Memory corrupt(wire);
    CHECK(analyze(corrupt).status == Status::Integrity);
}
#include "file.h"
#include <fstream>
TEST_CASE("Expanded formats agree across file pages and memory after deterministic mutations")
{
    constexpr auto path = "expanded-mutation.bin";
    for (auto &example : examples) {
        auto original = vectorBytes(example.name);
        for (unsigned mutation = 0; mutation < 5; ++mutation) {
            auto wire = original;
            if (mutation)
                wire[wire.size() * (mutation - 1) / 4] ^= Byte(1u << mutation);
            std::ofstream(path, std::ios::binary)
                    .write(reinterpret_cast<const char *>(wire.data()),
                           std::streamsize(wire.size()));
            auto file = openFile(path, 1);
            REQUIRE(file);
            Limits l;
            l.unit = example.unit;
            l.dictionary = 4096;
            l.output = 1u << 20;
            Memory memory(wire);
            auto first = analyze(memory, example.format, l);
            l.page = 1;
            l.quota = 3;
            auto next = analyze(*file, example.format, l);
            CAPTURE(example.name, mutation, first.diagnostic, next.diagnostic);
            REQUIRE(first.status == next.status);
            CHECK(first.preview == next.preview);
            CHECK(first.verified == next.verified);
            if (first.format == Format::Tar || first.format == Format::TarGzip
                || first.format == Format::TarBzip || first.format == Format::Gif
                || first.format == Format::Tiff || first.format == Format::Zip
                || first.format == Format::SevenZip) {
                CHECK(first.consumed == next.consumed);
                CHECK(first.logicalBits == next.logicalBits);
                CHECK(first.reserved == next.reserved);
                CHECK(first.decoded == next.decoded);
            }
            CHECK(next.verified <= next.delivered);
            CHECK(next.stats.plain.count == next.delivered);
            CHECK(next.thumbnail == first.thumbnail);
            for (auto &n : next.nodes) {
                CHECK(n.parent < n.id);
                CHECK(n.bits.begin <= n.bits.end);
                CHECK(n.bits.end <= 8 * wire.size());
            }
        }
    }
    std::filesystem::remove(path);
}
TEST_CASE("Explicit overrides and strong signatures precede the zlib hint")
{
    for (auto &example : examples) {
        Memory source(vectorBytes(example.name));
        CHECK(analyze(source, Format::Raw).format == Format::Raw);
        if (example.mode == Format::Auto)
            CHECK(analyze(source).format == example.format);
    }
    Memory source({ });
    CHECK(analyze(source, Format(1000)).status == Status::Unsupported);
}
TEST_CASE("ZIP archive index survives selection failure")
{
    auto wire = vectorBytes("two.zip");
    wire[6] ^= Byte{ 1 };
    Memory file(wire);
    Limits limits;
    limits.unit = 1;
    auto bad = analyze(file, Format::Zip, limits);
    CHECK(bad.status != Status::Complete);
    CHECK(std::ranges::count_if(bad.nodes, [](auto &n) { return n.kind == Kind::Unit; }) == 2);
    limits.unit = 2;
    CHECK(analyze(file, Format::Zip, limits).status == Status::Complete);
}
TEST_CASE("Raw LZMA checks the declared length")
{
    Memory stream(vectorBytes("raw1"));
    Limits limits;
    limits.dictionary = 4096;
    limits.rawSize = 3;
    CHECK(analyze(stream, Format::RawLzma, limits).status != Status::Complete);
    limits.lc = 9;
    CHECK(analyze(stream, Format::RawLzma, limits).status == Status::Invalid);
}
TEST_CASE("Nested and direct packets account for disjoint physical bits")
{
    for (auto name : { "wide.zip", "split.png", "sample.qoi" }) {
        Memory source(vectorBytes(name));
        Limits limits;
        limits.unit = 2;
        auto a = analyze(source, Format::Auto, limits);
        REQUIRE(a.status == Status::Complete);
        auto &stats = a.stats;
        REQUIRE(stats.packet > 0);
        CHECK(stats.packet + stats.framing + stats.unknown == source.size() * 8);
        if (a.format == Format::Qoi) {
            CHECK(stats.packet == 8 * 8);
            continue;
        }
        CHECK(stats.framing > 0);
        CHECK(std::ranges::any_of(
                a.nodes, [](auto &n) { return n.kind == Kind::Packet && n.block && n.sequence; }));
        if (a.format == Format::Png) {
            CHECK(stats.framing + stats.packet <= 8 * 15);
            for (auto &node : a.nodes)
                if (node.sequence) {
                    CHECK((node.bits.end <= 42 * 8 || node.bits.begin >= 54 * 8));
                }
        }
    }
}
TEST_CASE("Selecting a later frame isolates its checksum and links output to physical spans")
{
    for (auto format : { Format::Zstd, Format::Xz }) {
        auto second = vectorBytes(format == Format::Zstd ? "sample.zst" : "sample.xz");
        Bytes first = vectorBytes("unchecked.xz");
        if (format == Format::Zstd) {
            first = second;
            first[4] ^= Byte{ 4 };
            first.resize(first.size() - 4);
            for (auto v : { 0x50, 0x2a, 0x4d, 0x18, 1, 0, 0, 0, 42 })
                first.push_back(Byte(v));
        } else
            first.resize(first.size() + 4);
        auto start = first.size();
        first.insert(first.end(), second.begin(), second.end());
        Memory source(first);
        auto all = analyze(source);
        INFO(all.diagnostic);
        REQUIRE(all.status == Status::Complete);
        CHECK(all.verified == 0);
        auto target = [](auto &n) { return n.kind == Kind::Unit && n.value == 2; };
        auto unit = std::ranges::find_if(all.nodes, target);
        REQUIRE(unit != all.nodes.end());
        CHECK(unit->bits == Range{ start * 8, first.size() * 8 });
        CHECK(unit->output == Range{ 4, 8 });
        Limits limits;
        limits.unit = 2;
        auto selected = analyze(source, format, limits);
        REQUIRE(selected.status == Status::Complete);
        CHECK(selected.verified == 4);
        CHECK(selected.delivered == 4);
        CHECK(selected.preview == Bytes{ Byte{ 'A' }, Byte{ 'B' }, Byte{ 'C' }, Byte{ 'D' } });
        auto node = std::ranges::find_if(selected.nodes, target);
        REQUIRE(node != selected.nodes.end());
        CHECK(node->output == Range{ 0, 4 });
        CHECK(node->verified);
    }
}
namespace {
const Node &fieldAt(const Analysis &a, std::string_view name, Offset offset, Offset size)
{
    auto it = std::ranges::find_if(a.nodes, [&](auto &n) {
        return n.label == name && n.bits == Range{ offset * 8, (offset + size) * 8 };
    });
    INFO(name);
    REQUIRE(it != a.nodes.end());
    return *it;
}
} // namespace
TEST_CASE("TIFF scalar values and payload tables preserve byte order and spans")
{
    Memory wide(vectorBytes("wide.tif"));
    auto big = analyze(wide);
    CHECK(fieldAt(big, "Compression 259 [0]", 104, 2).value == 5);
    CHECK(fieldAt(big, "Strip offsets 273 [0]", 164, 8).value == 16);
    Memory classic(vectorBytes("sample.tif"));
    auto two = analyze(classic);
    CHECK(fieldAt(two, "Strip offsets 273 [0]", 108, 4).value == 8);
    CHECK(fieldAt(two, "Strip offsets 273 [0]", 382, 4).value == 282);
    Memory tiled(vectorBytes("tiles.tif"));
    auto planes = analyze(tiled);
    REQUIRE(planes.status == Status::Complete);
    CHECK(fieldAt(planes, "Tag 284 [0]", 1650, 2).value == 2);
    for (unsigned i = 0; i < 6; ++i) {
        auto slot = " [" + std::to_string(i) + "]";
        CHECK(fieldAt(planes, "Tile offsets 324" + slot, 1760 + 4 * i, 4).value == 8 + 256 * i);
        CHECK(fieldAt(planes, "Tile byte counts 325" + slot, 1748 + 2 * i, 2).value == 256);
    }
}
TEST_CASE("PNG palette indices and transparent keys retain full precision")
{
    Memory indexed(vectorBytes("palette.png"));
    auto palette = analyze(indexed);
    REQUIRE(palette.status == Status::Complete);
    CHECK(palette.preview == Bytes{ Byte{ 64 } });
    CHECK(fieldAt(palette, "Palette RGB 0", 41, 3).value == 0xff0000);
    CHECK(fieldAt(palette, "Palette alpha 0", 59, 1).value == 17);
    CHECK(palette.thumbnail[3] == Byte{ 17 });
    Memory rgb(vectorBytes("key.png"));
    auto color = analyze(rgb);
    CHECK(fieldAt(color, "Transparent blue", 45, 2).value == 0x9abc);
    REQUIRE(color.thumbnail.size() == 8);
    CHECK(color.thumbnail[3] == Byte{ 0 });
    Memory gray(vectorBytes("gray.png"));
    auto mono = analyze(gray);
    CHECK(fieldAt(mono, "Transparent gray", 41, 2).value == 0x1234);
    REQUIRE(mono.thumbnail.size() == 8);
    CHECK(mono.thumbnail[3] == Byte{ 0 });
}
TEST_CASE("TAR header and pax fields separate effective values and wrapped logical offsets")
{
    for (auto name : { "override.tar", "wrapped.tgz", "wrapped.tbz" }) {
        auto bytes = vectorBytes(name);
        Memory file(bytes);
        auto format = bytes.size() == 10240   ? Format::Tar
                : bytes.front() == Byte{ 31 } ? Format::TarGzip
                                              : Format::TarBzip;
        Limits l;
        l.unit = 1;
        auto a = analyze(file, format, l);
        REQUIRE(a.status == Status::Complete);
        auto node = [&](std::string_view label) -> const Node & {
            auto it = std::ranges::find(a.nodes, label, &Node::label);
            REQUIRE(it != a.nodes.end());
            return *it;
        };
        CHECK(node("Original name").text.starts_with("before"));
        CHECK(node("Original size").value == 1);
        CHECK(node("1  after").text.starts_with("Effective path after"));
        CHECK(node("Data").value == 4);
        CHECK(node("Padding").value == 508);
        if (format == Format::Tar) {
            CHECK(node("Data").bits == Range{ 1536 * 8, 1540 * 8 });
        } else {
            CHECK(node("Data").bits == Range{ 0, bytes.size() * 8 });
            CHECK(node("Data").text.find("[1536, 1540)") != std::string::npos);
            CHECK(node("Padding").text.find("[1540, 2048)") != std::string::npos);
        }
    }
}
TEST_CASE("GIF previous disposal and transparent pixels preserve the first canvas")
{
    Memory source(vectorBytes("dispose.gif"));
    Limits l;
    auto first = analyze(source);
    l.unit = 2;
    auto second = analyze(source, Format::Gif, l);
    l.unit = 3;
    auto third = analyze(source, Format::Gif, l);
    REQUIRE(third.status == Status::Complete);
    CHECK(third.preview == first.preview);
    CHECK(third.preview != second.preview);
    CHECK(std::ranges::any_of(third.nodes, [](auto &n) {
        return n.value == 3 && n.kind == Kind::Unit
                && n.text.find("transparent") != std::string::npos;
    }));
}
TEST_CASE("Copy files and multichannel signed PCM retain independent semantics")
{
    Memory plain(vectorBytes("copy.7z"));
    Limits limits;
    limits.unit = 1;
    auto copy = analyze(plain, Format::Auto, limits);
    CHECK(copy.preview == Bytes{ Byte{ 'A' }, Byte{ 'B' }, Byte{ 'C' }, Byte{ 'D' } });
    CHECK(std::ranges::any_of(copy.nodes,
                              [](auto &n) { return n.text.find("Copy") != std::string::npos; }));
    Memory stereo(vectorBytes("stereo.flac"));
    auto audio = analyze(stereo);
    REQUIRE(audio.status == Status::Complete);
    CHECK(audio.thumbHeight == 96);
    CHECK(std::ranges::any_of(audio.nodes, [](auto &n) {
        return n.label == "Channel 1" && n.text.find("min -32768") != std::string::npos;
    }));
    CHECK(std::ranges::any_of(audio.nodes, [](auto &n) {
        return n.label == "Channel 2" && n.text.find("max 1") != std::string::npos;
    }));
}
TEST_CASE("Solid archives can be cancelled and reopened")
{
    auto wire = vectorBytes("sample.7z");
    Memory file(wire);
    Limits l;
    l.unit = 2;
    Memory solid(vectorBytes("prefix.7z"));
    std::stop_source stop;
    std::jthread interrupt([&] {
        std::this_thread::sleep_for(std::chrono::milliseconds(15));
        stop.request_stop();
    });
    l.quota = 1;
    auto cancelled = analyze(solid, Format::SevenZip, l, stop.get_token());
    CHECK(cancelled.status == Status::Cancelled);
    CHECK(cancelled.verified == 0);
    CHECK(analyze(file, Format::Auto, l).verified == 4);
}
TEST_CASE("Oversize stream windows and dictionary declarations fail before output")
{
    auto zst = vectorBytes("sample.zst");
    zst[4] = Byte{ 0 };
    zst[5] = Byte{ 0x78 };
    Memory frame(zst);
    auto result = analyze(frame, Format::Zstd);
    CHECK(result.status == Status::Limit);
    CHECK(result.delivered == 0);
    CHECK(fieldAt(result, "Window", 5, 1).value == 1u << 25);
    auto lzma = vectorBytes("sample.lzma");
    lzma[4] = Byte{ 4 };
    Memory oversized(lzma);
    auto invalid = analyze(oversized, Format::Lzma);
    CHECK(invalid.status == Status::Limit);
    CHECK(invalid.delivered == 0);
}
TEST_CASE("A pax extension remains bounded after a large regular entry")
{
    auto tar = vectorBytes("override.tar");
    // Move the single octal digit from 1 to 10000 (4096) without changing the checksum.
    Bytes wire(tar.begin() + 1024, tar.begin() + 1536);
    std::swap(wire[124 + 10], wire[124 + 6]);
    wire.resize(512 + 4096);
    wire.insert(wire.end(), tar.begin(), tar.begin() + 3072);
    Memory source(wire);
    Limits limits;
    limits.unit = 2;
    auto a = analyze(source, Format::Tar, limits);
    INFO(a.diagnostic);
    REQUIRE(a.status == Status::Complete);
    CHECK(a.preview == Bytes{ Byte{ 'A' }, Byte{ 'B' }, Byte{ 'C' }, Byte{ 'D' } });
    CHECK(fieldAt(a, "pax attribute", 5120, 14).text.starts_with("14 path=after"));
    CHECK(fieldAt(a, "pax attribute", 5134, 9).text.starts_with("9 size=4"));
}
TEST_CASE("Unsupported Zstandard dictionaries leave the header visible")
{
    auto bytes = vectorBytes("sample.zst");
    bytes[4] |= Byte{ 1 };
    bytes.insert(bytes.begin() + 6, Byte{ 42 });
    Memory source(bytes);
    auto a = analyze(source);
    CHECK(a.status == Status::Unsupported);
    CHECK(fieldAt(a, "Dictionary ID", 6, 1).value == 42);
    CHECK(a.verified == 0);
    CHECK(std::ranges::none_of(a.nodes, [](auto &n) { return n.kind == Kind::Unit; }));
}
TEST_CASE("A corrupt second frame leaves the completed unit and both headers visible")
{
    for (auto format : { Format::Zstd, Format::Xz }) {
        bool zstd = format == Format::Zstd;
        auto frame = vectorBytes(zstd ? "sample.zst" : "sample.xz");
        auto wire = frame;
        frame[zstd ? 13 : 32] ^= Byte{ 1 };
        wire.insert(wire.end(), frame.begin(), frame.end());
        Memory source(wire);
        auto a = analyze(source, format);
        REQUIRE(a.status == Status::Integrity);
        CHECK(a.verified == 4);
        CHECK(std::ranges::count(a.nodes, zstd ? "Frame header" : "XZ stream header", &Node::label)
              == 2);
        CHECK(std::ranges::count(a.nodes, Kind::Unit, &Node::kind) == 1);
        CHECK(std::ranges::count(a.nodes, "Checksum passed", &Node::text) == 1);
        auto &unit = fieldAt(a, zstd ? "Zstandard frame 1" : "XZ stream 1", 0, frame.size());
        CHECK(unit.output == Range{ 0, 4 });
        CHECK(unit.text == "Checksum passed");
        Limits limits;
        limits.unit = 1;
        auto selected = analyze(source, format, limits);
        CHECK(selected.unit == 1);
        CHECK(selected.verified == 4);
        CHECK(selected.delivered == 4);
        CHECK(selected.status == Status::Integrity);
        limits.unit = 2;
        auto bad = analyze(source, format, limits);
        CHECK(bad.status == Status::Integrity);
        CHECK(bad.unit == 0);
    }
}
TEST_CASE("TIFF verification covers only completed DEFLATE bands")
{
    Memory checked(vectorBytes("flate.tif"));
    auto image = analyze(checked);
    REQUIRE(image.status == Status::Complete);
    CHECK(image.verified == 6);
    CHECK(image.description.find("DEFLATE band checks only") != std::string::npos);
    for (auto name : { "sample.tif", "wide.tif", "packed.tif", "tiles.tif" }) {
        Memory unchecked(vectorBytes(name));
        auto other = analyze(unchecked);
        REQUIRE(other.status == Status::Complete);
        CHECK(other.verified == 0);
        CHECK(other.description.find("No payload checksum") != std::string::npos);
    }
}
TEST_CASE("Mixed QOI opcodes link exact samples and reject malformed packets")
{
    auto bytes = vectorBytes("mixed.qoi");
    Memory source(bytes);
    auto a = analyze(source);
    INFO(a.diagnostic);
    REQUIRE(a.status == Status::Complete);
    Bytes expected;
    for (auto pixel :
         { 0x0a141e28, 0x0b131e28, 0x0d162328, 0x0d162328, 0x0d162328, 0x0d162328, 0x0a141e28 })
        for (auto shift : { 24, 16, 8, 0 })
            expected.push_back(Byte((pixel >> shift) & 255));
    CHECK(a.preview == expected);
    CHECK(a.thumbnail == expected);
    CHECK(fieldAt(a, "RGBA", 14, 5).output == Range{ 0, 4 });
    CHECK(fieldAt(a, "Diff", 19, 1).output == Range{ 4, 8 });
    CHECK(fieldAt(a, "Luma", 20, 2).output == Range{ 8, 12 });
    auto &run = fieldAt(a, "Run", 22, 1);
    CHECK(run.mapping == Mapping::Exact);
    CHECK(run.output == Range{ 12, 24 });
    CHECK(fieldAt(a, "Index", 23, 1).output == Range{ 24, 28 });
    CHECK(fieldAt(a, "End marker", 24, 8).kind == Kind::Field);
    for (auto at : { 7u, 22u, 24u, 31u }) {
        auto bad = bytes;
        bad[at] = at == 7 ? Byte{ 0 } : at == 22 ? Byte{ 0xc4 } : Byte{ 2 };
        Memory invalid(bad);
        auto result = analyze(invalid);
        CAPTURE(at, result.diagnostic);
        CHECK(result.status != Status::Complete);
        CHECK(result.verified == 0);
        CHECK(result.delivered <= expected.size());
        for (const auto &node : result.nodes)
            CHECK(node.output.end <= expected.size());
    }
    bytes.resize(17);
    Memory truncated(bytes);
    CHECK(analyze(truncated).status == Status::Truncated);
}
TEST_CASE("A failed frame selection never publishes the concatenation")
{
    for (auto format : { Format::Zstd, Format::Xz }) {
        auto bytes = vectorBytes(format == Format::Zstd ? "frames.zst" : "streams.xz");
        for (auto ordinal : { 3u, 2u }) {
            if (ordinal == 2)
                bytes[bytes.size() - (format == Format::Zstd ? 4 : 28)] ^= Byte{ 1 };
            Limits limits;
            limits.unit = ordinal;
            Memory file(bytes);
            auto result = analyze(file, format, limits);
            REQUIRE(result.status == (ordinal == 2 ? Status::Integrity : Status::Limit));
            CHECK(result.unit == 0);
            CHECK(result.consumed > 0);
            CHECK(result.preview.empty());
            CHECK(result.delivered == 0);
            CHECK(result.decoded == 0);
            CHECK(result.reserved == 0);
            CHECK(result.verified == 0);
            CHECK(result.stats.plain.count == 0);
            CHECK(result.stats.wire.count == bytes.size());
            CHECK(std::ranges::all_of(result.nodes, [](auto &n) { return !n.output.length(); }));
        }
    }
}
TEST_CASE("A leading PNG signature wins over an embedded ustar marker")
{
    auto png = vectorBytes("split.png");
    // A valid 221-byte tEXt chunk after IHDR puts ustar exactly at byte 257.
    Bytes text;
    for (auto v : { 0, 0, 0, 221, 116, 69, 88, 116, 120, 0 })
        text.push_back(Byte(v));
    text.resize(224, Byte{ 'Z' });
    for (auto v : { 117, 115, 116, 97, 114, 0x25, 0x11, 0xf2, 0x82 })
        text.push_back(Byte(v));
    png.insert(png.begin() + 33, text.begin(), text.end());
    Memory source(png);
    auto image = analyze(source);
    REQUIRE(image.format == Format::Png);
    REQUIRE(image.status == Status::Complete);
    CHECK(image.verified == 6);
    CHECK(analyze(source, Format::Tar).format == Format::Tar);
}
TEST_CASE("QOI end markers begin only after all declared pixels")
{
    for (auto size : { 22u, 26u, 31u }) {
        auto bytes = vectorBytes("sample.qoi");
        bytes.resize(size);
        Memory file(bytes);
        auto a = analyze(file);
        REQUIRE(a.status == (size == 31 ? Status::Invalid : Status::Truncated));
        CHECK(std::ranges::count(a.nodes, Kind::Packet, &Node::kind) == 2);
        CHECK(a.stats.packet == 64);
        CHECK(a.delivered == 6);
        CHECK(fieldAt(a, "RGB", 18, 4).output == Range{ 3, 6 });
        if (size == 31) {
            CHECK(fieldAt(a, "End marker", 22, 8).kind == Kind::Field);
            CHECK(fieldAt(a, "Trailing data", 30, 1).kind == Kind::Field);
        } else {
            CHECK(std::ranges::count(a.nodes, "End marker", &Node::label) == 0);
            if (size == 26)
                CHECK(fieldAt(a, "Partial end marker", 22, 4).kind == Kind::Field);
        }
    }
}
TEST_CASE("Decoder progress distinguishes wire streams from selected payloads")
{
    Limits l;
    l.unit = 1;
    for (auto format : { Format::Tar, Format::Gif, Format::TarGzip, Format::TarBzip }) {
        auto bytes = vectorBytes(format == Format::Tar               ? "sample.tar"
                                         : format == Format::Gif     ? "sample.gif"
                                         : format == Format::TarGzip ? "wrapped.tgz"
                                                                     : "wrapped.tbz");
        Memory file(bytes);
        auto a = analyze(file, format, l);
        CAPTURE(format, a.diagnostic, a.description);
        REQUIRE(a.status == Status::Complete);
        CHECK(a.consumed == bytes.size());
        CHECK(a.logicalBits > 0);
        CHECK(a.logicalBits <= bytes.size() * 8);
        if (format == Format::TarGzip || format == Format::TarBzip)
            CHECK(a.description.find("10240 logical TAR bytes") != std::string::npos);
        else
            CHECK(a.logicalBits == bytes.size() * 8);
        if (format == Format::Gif) {
            CHECK(a.decoded == 16);
            CHECK(a.delivered == 8);
            CHECK(a.validatedFrames == 2);
        } else {
            CHECK(a.decoded == 4);
            CHECK(a.members == 1);
        }
        bytes.pop_back();
        Memory shortFile(bytes);
        auto bad = analyze(shortFile, format, l);
        CHECK(bad.status == Status::Truncated);
        CHECK(bad.consumed > 0);
        CHECK(bad.consumed <= bytes.size());
        CHECK(bad.logicalBits > 0);
        CHECK(bad.logicalBits <= bytes.size() * 8);
        CHECK(bad.verified == 0);
    }
    for (auto name : { "sample.tif", "two.zip", "copy.7z" }) {
        Memory input(vectorBytes(name));
        auto a = analyze(input, Format::Auto, l);
        CAPTURE(name);
        REQUIRE(a.status == Status::Complete);
        CHECK(a.reserved == a.delivered);
        CHECK(a.consumed == a.delivered);
        CHECK(a.logicalBits == a.consumed * 8);
        CHECK(a.consumed < input.size());
    }
    auto zip = vectorBytes("two.zip");
    zip[35] ^= Byte{ 1 };
    Memory corrupt(zip);
    auto failed = analyze(corrupt, Format::Zip, l);
    CHECK(failed.status == Status::Integrity);
    CHECK(failed.consumed == 5);
    CHECK(failed.logicalBits == 40);
    CHECK(failed.verified == 0);
}
namespace {
Analysis inspectBytes(Bytes wire, Format format = Format::Auto, Limits limits = { })
{
    Memory file(std::move(wire));
    return analyze(file, format, limits);
}
void rejects(Bytes wire, Status expected, Format format = Format::Auto, Limits limits = { })
{
    auto a = inspectBytes(std::move(wire), format, limits);
    CAPTURE(a.format, a.diagnostic);
    CHECK(a.status == expected);
    CHECK(a.verified == 0);
}
} // namespace
TEST_CASE("Archive acceptance rejects encryption flags split volumes and corrupt metadata")
{
    Bytes empty(22);
    empty[0] = Byte{ 0x50 };
    empty[1] = Byte{ 0x4b };
    empty[2] = Byte{ 5 };
    empty[3] = Byte{ 6 };
    auto listed = inspectBytes(empty);
    CHECK(listed.format == Format::Zip);
    CHECK(listed.status == Status::Structure);
    CHECK(listed.verified == 0);
    auto zip = vectorBytes("two.zip");
    zip[6] |= Byte{ 1 };
    zip[79 + 8] |= Byte{ 1 };
    rejects(zip, Status::Unsupported);
    zip = vectorBytes("two.zip");
    zip[zip.size() - 18] = Byte{ 1 };
    rejects(zip, Status::Unsupported);
    rejects(vectorBytes("encrypted-method.7z"), Status::Unsupported);
    rejects(vectorBytes("dictionary.7z"), Status::Limit);
    auto volume = vectorBytes("copy.7z");
    volume.resize(48);
    rejects(volume, Status::Truncated);
    auto corrupt = vectorBytes("copy.7z");
    corrupt[32] ^= Byte{ 1 };
    Limits limits;
    limits.unit = 1;
    rejects(corrupt, Status::Integrity, Format::SevenZip, limits);
    limits.unit = 2;
    auto emptyFile = inspectBytes(vectorBytes("separate.7z"), Format::SevenZip, limits);
    REQUIRE(emptyFile.status == Status::Complete);
    CHECK(emptyFile.delivered == 0);
    CHECK(emptyFile.verified == 0);
    CHECK(emptyFile.unit == 2);
    auto tar = vectorBytes("sample.tar");
    tar.front() ^= Byte{ 1 };
    rejects(tar, Status::Integrity);
    tar = vectorBytes("sample.tar");
    tar.resize(1600);
    rejects(tar, Status::Truncated);
    rejects(vectorBytes("link.tar"), Status::Unsupported);
}
TEST_CASE("Image acceptance checks animation order geometry and replay budgets")
{
    rejects(vectorBytes("animation.png"), Status::Unsupported);
    auto png = vectorBytes("palette.png");
    png[47] ^= Byte{ 1 };
    rejects(png, Status::Integrity);
    png = vectorBytes("palette.png");
    std::rotate(png.begin() + 33, png.begin() + 51, png.begin() + 65);
    rejects(png, Status::Invalid);
    auto gif = inspectBytes(vectorBytes("interlace.gif"));
    REQUIRE(gif.status == Status::Complete);
    CHECK(gif.verified == 0);
    CHECK(std::ranges::any_of(gif.nodes, [](auto &n) {
        return n.kind == Kind::Unit && n.text.find("interlaced") != std::string::npos;
    }));
    REQUIRE(gif.preview.size() == 32);
    for (unsigned y = 0; y < 8; ++y)
        for (unsigned c = 0; c < 4; ++c)
            CHECK(gif.preview[4 * y + c] == Byte(c == y % 4 || y % 4 == 3 || c == 3 ? 255 : 0));
    auto broken = vectorBytes("sample.gif");
    broken[57] = Byte{ 255 }; // Sub-block extends past EOF.
    rejects(broken, Status::Invalid);
    Limits l;
    l.output = 16;
    l.unit = 3;
    auto limited = inspectBytes(vectorBytes("background.gif"), Format::Gif, l);
    CHECK(limited.status == Status::Limit);
    CHECK(limited.preview.empty());
    CHECK(limited.validatedFrames == 2);
    CHECK(limited.verified == 0);
    auto tiff = vectorBytes("sample.tif");
    tiff[208] = Byte{ 14 };
    tiff[209] = Byte{ 0 }; // First directory points to itself.
    rejects(tiff, Status::Invalid);
    tiff = vectorBytes("sample.tif");
    tiff[111] = Byte{ 1 }; // Strip offset exceeds the input.
    rejects(tiff, Status::Invalid);
    tiff = vectorBytes("sample.tif");
    tiff[36] = tiff[37] = tiff[48] = tiff[49] = Byte{ 255 };
    rejects(tiff, Status::Limit);
}
TEST_CASE("Stream acceptance checks compressed resets filters and metadata termination")
{
    auto zstd = vectorBytes("sample.zst");
    zstd.resize(10);
    zstd[4] = Byte{ 32 }; // Single segment without checksum.
    zstd[5] = Byte{ 4 };
    zstd[6] = Byte{ 0x23 }; // Last block, RLE, four bytes.
    auto repeated = inspectBytes(zstd);
    REQUIRE(repeated.status == Status::Complete);
    CHECK(repeated.preview == Bytes(4, Byte{ 'A' }));
    CHECK(repeated.verified == 0);
    CHECK(fieldAt(repeated, "RLE block", 6, 4).value == 4);
    auto compressed = inspectBytes(vectorBytes("compressed.zst"));
    CHECK(compressed.verified == 64);
    CHECK(std::ranges::count(compressed.nodes, "Compressed block", &Node::label) == 1);
    auto alone = vectorBytes("sample.lzma");
    std::fill_n(alone.begin() + 5, 8, Byte{ });
    alone[5] = Byte{ 4 };
    auto known = inspectBytes(alone, Format::Lzma);
    CHECK(known.status == Status::Complete);
    CHECK(known.delivered == 4);
    CHECK(known.verified == 0);
    alone = vectorBytes("sample.lzma");
    alone.pop_back();
    rejects(alone, Status::Truncated, Format::Lzma);
    Limits l;
    l.dictionary = 4096;
    auto reset = inspectBytes(vectorBytes("reset.lzma2"), Format::Lzma2, l);
    REQUIRE(reset.status == Status::Complete);
    CHECK(reset.verified == 0);
    CHECK(fieldAt(reset, "Reset dictionary", 0, 1).value == 224);
    CHECK(fieldAt(reset, "Reset state", 13, 1).value == 192);
    CHECK(std::ranges::count(reset.nodes, "Properties", &Node::label) == 2);
    CHECK(std::ranges::count(reset.nodes, "Compressed chunk", &Node::label) == 2);
    auto power = inspectBytes(vectorBytes("power.xz"));
    CHECK(power.status == Status::Complete);
    CHECK(power.verified == 8);
    CHECK(fieldAt(power, "PowerPC", 14, 2).value == 5);
    auto xz = vectorBytes("sample.xz");
    xz[7] = Byte{ 10 }; // Unsupported SHA-256 check with matching header CRC.
    std::array check{ Byte{ 0xe1 }, Byte{ 0xfb }, Byte{ 0x0c }, Byte{ 0xa1 } };
    std::ranges::copy(check, xz.begin() + 8);
    rejects(xz, Status::Unsupported);
    xz = vectorBytes("sample.xz");
    xz[14] = Byte{ 0x44 }; // Unsupported filter with matching block header CRC.
    std::array filter{ Byte{ 0x9d }, Byte{ 0xb1 }, Byte{ 0xdc }, Byte{ 0xfb } };
    std::ranges::copy(filter, xz.begin() + 20);
    rejects(xz, Status::Unsupported);
    xz = vectorBytes("sample.xz");
    xz[44] ^= Byte{ 1 };
    auto badIndex = inspectBytes(xz);
    CHECK(badIndex.status == Status::Integrity);
    CHECK(badIndex.verified == 4); // The earlier block still passed its check.
    xz = vectorBytes("sample.xz");
    xz.push_back(Byte{ });
    auto padding = inspectBytes(xz);
    CHECK(padding.status == Status::Truncated);
    CHECK(padding.verified == 4);
    auto meta = inspectBytes({ Byte{ 0x5a }, Byte{ 1 }, Byte{ 'o' }, Byte{ 'k' } }, Format::Brotli);
    CHECK(meta.status == Status::Complete);
    CHECK(meta.blocks == 1);
    CHECK(meta.delivered == 0);
    CHECK(meta.verified == 0);
    auto empty = inspectBytes({ Byte{ 6 } }, Format::Brotli);
    CHECK(empty.status == Status::Complete);
    CHECK(empty.blocks == 1);
    CHECK(empty.verified == 0);
    for (auto byte : { Byte{ 0x11 }, Byte{ 0x91 } }) {
        auto reserved = inspectBytes({ byte }, Format::Brotli);
        CHECK(reserved.status == Status::Unsupported);
        CHECK(reserved.verified == 0);
        REQUIRE(reserved.nodes.size() == 1);
        CHECK(reserved.nodes.front().label == "Reserved window extension");
        CHECK(reserved.nodes.front().bits == Range{ 0, 7 });
    }
    auto brotli = vectorBytes("sample.br");
    brotli.push_back(Byte{ });
    rejects(brotli, Status::Invalid, Format::Brotli);
    brotli.resize(6);
    rejects(brotli, Status::Truncated, Format::Brotli);
}
TEST_CASE("FLAC acceptance retains a checked 24 bit prefix on a truncated variable frame")
{
    auto bytes = vectorBytes("variable.flac");
    auto full = inspectBytes(bytes);
    REQUIRE(full.status == Status::Complete);
    CHECK(full.validatedFrames == 2);
    CHECK(full.verified == 72);
    CHECK(full.description.find("24 bit") != std::string::npos);
    CHECK(std::ranges::any_of(full.nodes, [](auto &n) {
        return n.text.find("min -8388608 · max 8388607") != std::string::npos;
    }));
    bytes.pop_back();
    auto partial = inspectBytes(bytes);
    CHECK(partial.status == Status::Truncated);
    CHECK(partial.validatedFrames == 1);
    CHECK(partial.delivered == 48);
    CHECK(partial.verified == 48);
    CHECK(std::ranges::equal(partial.preview, std::span(full.preview).first(48)));
}
TEST_CASE("A trailing global pax record precedes the TAR end markers")
{
    Limits l;
    l.unit = 1;
    auto a = inspectBytes(vectorBytes("global.tar"), Format::Tar, l);
    REQUIRE(a.status == Status::Complete);
    CHECK(a.members == 1);
    CHECK(a.delivered == 4);
    CHECK(a.verified == 0);
    CHECK(fieldAt(a, "Global pax", 2048, 524).kind == Kind::Scope);
    CHECK(fieldAt(a, "pax attribute", 2560, 12).text.starts_with("12 mtime=42"));
    CHECK(fieldAt(a, "pax padding", 2572, 500).value == 500);
    CHECK(fieldAt(a, "End markers and padding", 3072, 1024).kind == Kind::Field);
}
TEST_CASE("Seekable inspectors use bounded reads beyond four GiB")
{
    constexpr auto gap = Sparse::gap;
    for (auto format : { Format::Zip, Format::Tiff }) {
        Sparse source(format);
        Limits l;
        l.unit = format == Format::Zip ? 2 : 1;
        l.input = 128 << 10;
        auto a = analyze(source, Format::Auto, l);
        CAPTURE(format, a.diagnostic, source.total);
        REQUIRE(a.status == Status::Complete);
        CHECK(a.format == format);
        CHECK(a.size == source.size());
        CHECK(source.total < 3 * l.input);
        CHECK(a.stats.wire.count == l.input);
        if (format == Format::Zip) {
            CHECK(a.verified == 4);
            CHECK(fieldAt(a, "Local header", gap + 39, 30).value == gap + 39);
            CHECK(fieldAt(a, "Payload", gap + 73, 6).output == Range{ 0, 4 });
            CHECK(fieldAt(a, "2  same", gap + 129, 62).value == 2);
            CHECK(std::ranges::any_of(a.nodes, [](auto &n) {
                return n.kind == Kind::Packet && n.bits.begin >= (Sparse::gap + 73) * 8
                        && n.bits.end <= (Sparse::gap + 79) * 8 && n.mapping == Mapping::Exact;
            }));
        } else {
            CHECK(a.verified == 0);
            CHECK(a.thumbnail.size() == 8);
            CHECK(fieldAt(a, "Strip offsets 273 [0]", gap + 164, 8).value == gap + 16);
            CHECK(fieldAt(a, "Tag 318 [0]", gap + 408, 8).value != 0);
        }
        source.failure = ReadStatus::Pending;
        CHECK(analyze(source, format, l).status == Status::Pending);
        source.failure = ReadStatus::Error;
        CHECK(analyze(source, format, l).status == Status::Io);
        source.failure.reset();
        l.input = 8;
        CHECK(analyze(source, format, l).status == Status::Limit);
    }
}
TEST_CASE("Raster limits preserve image headers and wire structure")
{
    auto check = [](const Analysis &a) {
        INFO(a.diagnostic);
        CHECK(a.status == Status::Limit);
        CHECK(a.delivered == 0);
        CHECK(a.verified == 0);
        CHECK(a.preview.empty());
        CHECK(a.thumbnail.empty());
        CHECK(a.width == 4096);
        CHECK(a.height == 2160);
        CHECK(a.description.find("4096 × 2160") != std::string::npos);
    };
    auto png = inspectBytes(vectorBytes("large.png"));
    check(png);
    CHECK(fieldAt(png, "Width", 16, 4).value == 4096);
    CHECK(fieldAt(png, "Height", 20, 4).value == 2160);
    CHECK(fieldAt(png, "IEND", png.size - 12, 12).kind == Kind::Scope);
    auto gif = vectorBytes("sample.gif");
    gif[6] = Byte{ 0 };
    gif[7] = Byte{ 16 };
    gif[8] = Byte{ 112 };
    gif[9] = Byte{ 8 };
    auto screen = inspectBytes(gif);
    check(screen);
    CHECK(fieldAt(screen, "Logical screen", 0, 13).kind == Kind::Field);
    CHECK(fieldAt(screen, "Trailer", gif.size() - 1, 1).kind == Kind::Field);
    CHECK(std::ranges::count(screen.nodes, "Image descriptor", &Node::label) == 2);
    auto qoi = vectorBytes("sample.qoi");
    qoi.resize(14);
    qoi[6] = Byte{ 16 };
    qoi[7] = Byte{ 0 };
    qoi[10] = Byte{ 8 };
    qoi[11] = Byte{ 112 };
    // An opaque black image encoded as runs of at most 62 pixels.
    constexpr auto pixels = 4096 * 2160;
    qoi.insert(qoi.end(), pixels / 62, Byte{ 0xfd });
    if (pixels % 62)
        qoi.push_back(Byte(0xc0 + pixels % 62 - 1));
    qoi.insert(qoi.end(), 7, Byte{ 0 });
    qoi.push_back(Byte{ 1 });
    Limits l;
    l.records = 16;
    auto runs = inspectBytes(qoi, Format::Qoi, l);
    check(runs);
    CHECK(fieldAt(runs, "QOI header", 0, 14).kind == Kind::Field);
    CHECK(fieldAt(runs, "Run", 14, 1).output == Range{ 0, 62 * 3 });
    CHECK(runs.nodes.size() <= l.records);
}
TEST_CASE("TIFF indexes oversized pages and applies raster and scratch limits on selection")
{
    for (unsigned unit : { 1u, 2u, 3u }) {
        Limits l;
        l.unit = unit;
        auto a = inspectBytes(vectorBytes("mixed.tif"), Format::Tiff, l);
        CAPTURE(unit, a.status, a.diagnostic, a.description);
        REQUIRE(a.unit == unit);
        CHECK(std::ranges::count(a.nodes, Kind::Unit, &Node::kind) == 3);
        if (unit == 1) {
            REQUIRE(a.status == Status::Complete);
            CHECK(a.verified == 6);
            CHECK(a.thumbnail.size() == 8);
            CHECK(a.preview
                  == Bytes{ Byte{ 255 }, Byte{ 0 }, Byte{ 0 }, Byte{ 255 }, Byte{ 0 }, Byte{ 0 } });
        } else {
            CHECK(a.status == Status::Limit);
            CHECK(a.width == (unit == 2 ? 4096 : 3000));
            CHECK(a.height == (unit == 2 ? 1440 : 1100));
            CHECK(a.diagnostic.find(unit == 2 ? "raster" : "workspace") != std::string::npos);
            CHECK(a.delivered == 0);
            CHECK(a.verified == 0);
            CHECK(a.preview.empty());
            CHECK(a.thumbnail.empty());
        }
    }
}
TEST_CASE("FLAC layout requires a successfully inspected STREAMINFO")
{
    auto check = [](Bytes wire, Status expected) {
        auto a = inspectBytes(std::move(wire));
        CAPTURE(a.description, a.diagnostic);
        CHECK(a.format == Format::Flac);
        CHECK(a.status == expected);
        CHECK(a.description.find("Hz") == std::string::npos);
        CHECK(a.description.find("channels") == std::string::npos);
        CHECK(a.description.find("PCM") == std::string::npos);
        CHECK(a.delivered == 0);
        CHECK(a.verified == 0);
        CHECK(a.thumbnail.empty());
    };
    auto sample = vectorBytes("sample.flac");
    check(Bytes(sample.begin(), sample.begin() + 4), Status::Truncated);
    check(Bytes(sample.begin(), sample.begin() + 41), Status::Truncated);
    sample[8] = sample[9] = Byte{ }; // Invalid minimum block size.
    check(sample, Status::Invalid);
    auto valid = inspectBytes(vectorBytes("sample.flac"));
    CHECK(valid.description.find("8000 Hz · 1 channels · 16 bit signed PCM") != std::string::npos);
}
TEST_CASE("ZIP child failures preserve the parent index and selected payload")
{
    struct Interrupt final : Source
    {
        Memory data{ vectorBytes("wide.zip") };
        std::stop_source cancel;
        Status fault = Status::Io;
        bool interrupted = false;
        Offset size() const override { return data.size(); }
        Read read(Offset at, std::span<Byte> target) override
        {
            // The parent's page cache reads the complete file at offset 0.
            // Only the child reads the exact DEFLATE slice at offset 73.
            if (at == 73 && target.size() == 6 && !interrupted) {
                interrupted = true;
                if (fault == Status::Cancelled)
                    cancel.request_stop();
                else
                    return { fault == Status::Pending ? ReadStatus::Pending : ReadStatus::Error };
            }
            return data.read(at, target);
        }
    };
    for (auto status : { Status::Pending, Status::Io, Status::Cancelled }) {
        Interrupt input;
        input.fault = status;
        Limits l;
        l.unit = 2;
        auto a = analyze(input, Format::Zip, l, input.cancel.get_token());
        CAPTURE(status, a.diagnostic, a.description);
        REQUIRE(input.interrupted);
        CHECK(a.status == status);
        CHECK(a.childReadFailed == (status == Status::Io));
        CHECK(!a.diagnostic.empty());
        CHECK(a.description.find("budget") == std::string::npos);
        CHECK(a.unit == 2);
        CHECK(a.delivered == 4);
        CHECK(a.verified == 4);
        CHECK(a.preview == Bytes{ Byte{ 'A' }, Byte{ 'B' }, Byte{ 'C' }, Byte{ 'D' } });
        CHECK(std::ranges::count(a.nodes, Kind::Unit, &Node::kind) == 2);
        CHECK(fieldAt(a, "Payload", 73, 6).output == Range{ 0, 4 });
        CHECK(std::ranges::none_of(a.nodes, [](auto &n) { return n.kind == Kind::Packet; }));
        auto retried = analyze(input, Format::Zip, l);
        REQUIRE(retried.status == Status::Complete);
        CHECK(std::ranges::any_of(retried.nodes, [](auto &n) { return n.kind == Kind::Packet; }));
    }
}
TEST_CASE("PNG filtered bytes use the remaining work budget beyond the raster cap")
{
    Limits l;
    l.output = 32 << 20;
    l.preview = 256 << 10;
    l.records = 4096;
    l.metadata = 2 << 20;
    auto image = inspectBytes(vectorBytes("trace.png"), Format::Png, l);
    CAPTURE(image.description, image.diagnostic);
    REQUIRE(image.status == Status::Complete);
    CHECK(image.delivered == 8 << 20);
    CHECK(image.verified == image.delivered);
    CHECK(image.preview.size() == l.preview);
    CHECK(image.description.find("budget") == std::string::npos);
    CHECK(image.stats.packet > 0);
    CHECK(std::ranges::any_of(image.nodes, [](auto &n) { return n.kind == Kind::Packet; }));
    l.output = 16 << 20; // The filter byte on every row exceeds the remaining 8 MiB.
    auto limited = inspectBytes(vectorBytes("trace.png"), Format::Png, l);
    CHECK(limited.status == Status::Complete);
    CHECK(limited.delivered == image.delivered);
    CHECK(limited.preview == image.preview);
    CHECK(limited.description.find("budget") != std::string::npos);
    CHECK(limited.stats.packet == 0);
}
TEST_CASE("FLAC frame decoding uses the same snapshot as STREAMINFO inspection")
{
    struct Changing final : Source
    {
        Memory original{ vectorBytes("sample.flac") };
        unsigned reads = 0;
        Offset size() const override { return original.size(); }
        Read read(Offset at, std::span<Byte> target) override
        {
            auto result = original.read(at, target);
            // After the probe, present a 12-bit STREAMINFO once. Every
            // subsequent read returns the original 16-bit layout.
            if (++reads == 2 && at == 0 && result.count > 21)
                target[21] = Byte{ 0xb0 };
            return result;
        }
    } input;
    auto wire = vectorBytes("sample.flac");
    wire[21] = Byte{ 0xb0 };
    auto expected = inspectBytes(wire);
    auto actual = analyze(input);
    CAPTURE(actual.description, actual.diagnostic, input.reads);
    CHECK(actual.description.find("12 bit signed PCM") != std::string::npos);
    CHECK(actual.status == expected.status);
    CHECK(actual.diagnostic == expected.diagnostic);
    CHECK(actual.delivered == expected.delivered);
    CHECK(actual.preview == expected.preview);
    CHECK(actual.verified == expected.verified);
    CHECK(actual.thumbnail == expected.thumbnail);
    CHECK(input.reads == 3); // Probe, inspection snapshot and statistics.
}
TEST_CASE("ZIP traces report a record budget that leaves no room for child events")
{
    for (auto records : { 10u, 11u }) {
        Limits l;
        l.unit = 2;
        l.records = records;
        auto a = inspectBytes(vectorBytes("wide.zip"), Format::Zip, l);
        CAPTURE(records, a.description, a.nodes.size());
        CHECK(a.status == Status::Complete);
        CHECK(a.verified == 4);
        CHECK(a.delivered == 4);
        CHECK(a.nodes.size() == 10);
        CHECK(a.description.find("Child trace unavailable within budget") != std::string::npos);
        CHECK(fieldAt(a, "Payload", 73, 6).output == Range{ 0, 4 });
        CHECK(std::ranges::none_of(a.nodes, [](auto &n) { return n.kind == Kind::Packet; }));
    }
}

TEST_CASE("PNG Paeth sample and one token survive arbitrary IDAT cuts")
{
    for (auto name : { "worked.png", "worked2.png", "worked3.png", "stored.png" }) {
        CAPTURE(name);
        Memory input(vectorBytes(name));
        auto a = analyze(input);
        REQUIRE(a.pngData);
        auto &s = *a.png;
        for (auto &node : a.nodes) {
            if (node.kind != Kind::Packet)
                continue;
            REQUIRE(node.parent);
            auto &chunk = a.nodes[node.parent - 1];
            CHECK(chunk.label == "IDAT");
            CHECK(node.bits.begin >= chunk.bits.begin + 64);
            CHECK(node.bits.end <= chunk.bits.end - 32);
        }
        CHECK(s.raster == 12);
        CHECK(s.filtered == 14);
        CHECK(s.rows == 2);
        CHECK(a.size == 45 + 12 * s.chunks + s.zlib);
        PngQuery q;
        q.pixel = { 1, 1 };
        auto r = explainPng(*a.pngData, q);
        CHECK(r.error.empty());
        CHECK(r.marker == 7);
        CHECK(r.filtered == 11);
        CHECK(r.raster == 9);
        CHECK(r.left == 110);
        CHECK(r.above == 90);
        CHECK(r.corner == 88);
        CHECK(r.prediction == 110);
        CHECK(r.residual == 10);
        CHECK(r.result == 120);
        CHECK(r.sample == 120);
        REQUIRE(r.pixelBytes.size() == 3);
        CHECK(r.intervals == std::vector<Range>{ { 11, 14 } });
        for (unsigned i = 0; i < 3; ++i) {
            auto &byte = r.pixelBytes[i];
            CHECK(byte.at == 11 + i);
            CHECK(byte.producer.number == (s.types[0] ? 1 : 12 + i));
            CHECK(byte.producer.output.contains(byte.at));
            CHECK(byte.residual == (i == 0 ? 10 : i + 1));
            CHECK(byte.prediction + byte.residual == r.channels[i]);
        }
        if (s.types[0]) {
            CHECK(r.fragments == std::vector<Range>{ { 1048, 1056 } });
            CHECK(r.token.output == Range{ 0, 14 });
        } else {
            CHECK(r.token.bits == Range{ 107, 115 });
            CHECK(r.token.number == 12);
            CHECK(r.ribbon == "00111010");
            CHECK(r.widths[1].size() == 288);
            if (s.chunks == s.zlib) {
                CHECK(r.fragments == std::vector<Range>{ { 1683, 1688 }, { 1784, 1787 } });
                CHECK(r.chunks == std::vector<Range>{ { 202, 215 }, { 215, 228 } });
            }
        }
        for (auto part : r.fragments) {
            q.locate = Locate::FileBit;
            q.at = part.begin;
            auto back = explainPng(*a.pngData, q);
            CHECK(back.pixel == r.pixel);
            CHECK(back.token.sequence == r.token.sequence);
        }
        q.locate = Locate::Filtered;
        q.at = 7;
        auto marker = explainPng(*a.pngData, q);
        CHECK(marker.isMarker);
        CHECK(marker.pixelBytes.empty());
        CHECK(marker.filter == 4);
        CHECK(marker.filtered == 7);
        CHECK(marker.result == 0);
        CHECK(marker.prediction == 0);
        CHECK(marker.above == 0);
        CHECK(marker.sample == 0);
        CHECK(marker.rgba == 0);
        CHECK(marker.colors.empty());
        CHECK(marker.raster == 0);
        CHECK(!marker.fragments.empty());
        CHECK(marker.intervals == std::vector<Range>{ { 7, 14 } });
        q = { };
        q.groupWidth = 2;
        q.groupHeight = 2;
        auto group = explainPng(*a.pngData, q);
        CHECK(group.intervals == std::vector<Range>{ { 1, 7 }, { 8, 14 } });
    }
}
TEST_CASE("PNG predictors use reconstructed bytes, including packed padding")
{
    Memory file(vectorBytes("filters.png"));
    auto image = analyze(file);
    REQUIRE(image.pngData);
    const unsigned values[][3] = {
        { 0, 0, 0 }, { 250, 6, 5 }, { 0, 0, 4 }, { 10, 10, 7 }, { 10, 10, 7 }
    };
    for (unsigned y = 0; y < 5; ++y)
        for (unsigned x = 0; x < 3; ++x) {
            PngQuery q;
            q.pixel = { x, y };
            auto r = explainPng(*image.pngData, q);
            CAPTURE(x, y, r.result);
            CHECK(r.filter == y);
            CHECK(r.sample == values[y][x]);
            if (!x)
                CHECK(r.left == 0);
            if (!y) {
                CHECK(r.above == 0);
                CHECK(r.adaptive == 0);
            }
            if (y == 2)
                CHECK(r.adaptive == 0);
            if (y == 4)
                CHECK(r.adaptive == 2);
        }
    Memory ties(vectorBytes("ties.png"));
    auto paeth = analyze(ties);
    REQUIRE(paeth.pngData);
    for (auto x : { 1u, 3u }) {
        PngQuery pixel;
        pixel.pixel = { x, 1 };
        auto tie = explainPng(*paeth.pngData, pixel);
        CHECK(tie.left + tie.above - tie.corner == 6);
        CHECK(tie.prediction == 9);
    }
    Memory packed(vectorBytes("packed.png"));
    auto a = analyze(packed);
    REQUIRE(a.pngData);
    PngQuery q;
    q.pixel = { 2, 1 };
    auto r = explainPng(*a.pngData, q);
    CHECK(r.padding == 2);
    CHECK(r.shift == 2);
    CHECK(r.sample == 3);
    CHECK(r.above == 27);
    CHECK(r.result == 30);
    CHECK(r.residual == 3);
}
TEST_CASE("PNG pass geometry, transparency and verified fixed filter candidates round trip")
{
    for (auto name :
         { "alpha.png", "worked.png", "suggested.png", "grayalpha.png", "gray.png", "key.png",
           "palette.png", "packed.png", "nibbles.png", "passes.png", "adam.png" }) {
        CAPTURE(name);
        auto bytes = vectorBytes(name);
        Memory input(bytes);
        auto original = analyze(input);
        REQUIRE(original.pngData);
        auto &s = *original.png;
        for (unsigned x = 0; x < original.width; ++x)
            for (unsigned y = 0; y < original.height; ++y)
                for (unsigned c = 0; c < s.channels; ++c)
                    for (unsigned b = 0; b < (s.depth == 16 ? 2u : 1u); ++b) {
                        PngQuery q;
                        q.pixel = { x, y, c, b };
                        q.left = x;
                        q.top = y;
                        q.width = q.height = 1;
                        auto r = explainPng(*original.pngData, q);
                        REQUIRE(r.error.empty());
                        REQUIRE(r.pixelBytes.size() == (s.depth * s.channels + 7) / 8);
                        CHECK(r.neighborhood[12].channels == r.channels);
                        REQUIRE(r.tile.data.size() == PngTile::stride);
                        for (unsigned j = 0; j < s.channels; ++j) {
                            auto &item = r.pixelBytes[j * (s.depth == 16 ? 2 : 1) + b];
                            CHECK(r.tile.data[PngTile::residual + j] == Byte(item.residual));
                            CHECK(item.producer.output.contains(item.at));
                            if (j == c) {
                                CHECK(item.at == r.filtered);
                                CHECK(item.prediction == r.prediction);
                                CHECK(item.result == r.result);
                                CHECK(item.residual == r.residual);
                                CHECK(item.producer.number == r.token.number);
                            }
                        }
                        CHECK(r.pixel == q.pixel);
                        auto order = q;
                        order.locate = Locate::Sequence;
                        order.at = r.sequence;
                        CHECK(explainPng(*original.pngData, order).pixel == q.pixel);
                        CHECK(r.filtered < s.filtered);
                        q.locate = Locate::Filtered;
                        q.at = r.filtered;
                        auto back = explainPng(*original.pngData, q);
                        CHECK(back.filtered == r.filtered);
                        if (s.depth >= 8)
                            CHECK(back.pixel == q.pixel);
                        if (s.adam)
                            CHECK(r.pass <= 7);
                        if (s.indexed) {
                            CHECK(r.colors.find("PLTE") != std::string::npos);
                            CHECK((r.rgba & 255) == (x ? 255 : 17));
                        }
                        if (std::string_view(name) == "grayalpha.png" && c == 0)
                            CHECK(r.sample == 4660 + x);
                        if (std::string_view(name) == "key.png")
                            CHECK((r.rgba & 255) == (x ? 255 : 0));
                    }
        for (unsigned i = 0; i < 5; ++i) {
            CAPTURE(i);
            Bytes wire;
            double ms = 0;
            auto encoded = encodePng(*original.pngData, i, { }, { }, 12, wire, ms);
            INFO(encoded.diagnostic);
            REQUIRE(encoded.status == Status::Complete);
            CHECK(encoded.png->filters[i] == s.rows);
            CHECK(encoded.png->adam == s.adam);
            CHECK(encoded.preview == original.preview);
            CHECK(encoded.size == wire.size());
            CHECK(encoded.encodingMs == ms);
            auto first = explainPng(*encoded.pngData, { });
            CHECK(first.filter == i);
            CHECK(first.sample == explainPng(*original.pngData, { }).sample);
        }
        Bytes copy(bytes.size());
        CHECK(readExact(input, 0, copy) == Status::Complete);
        CHECK(copy == bytes);
    }
}
TEST_CASE("PNG worker retains original across failed and interrupted run changes")
{
    Worker worker;
    auto run = [&](Offset generation, int filter, Offset limit = 1 << 20) -> Snapshot {
        Job job{ generation, { }, Format::Png };
        if (filter == -2)
            job.candidate = vectorBytes("worked.png");
        job.pngFilter = filter;
        job.limits.input = limit;
        worker.open(std::move(job));
        for (int i = 0; i < 1000; ++i) {
            if (auto reply = worker.poll()) {
                if (auto *snapshot = std::get_if<Snapshot>(&*reply)) {
                    CHECK((*snapshot)->generation == generation);
                    return *snapshot;
                }
                CHECK(std::get<PageReply>(*reply).generation == generation);
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        return { };
    };
    auto original = run(1, -2);
    REQUIRE(original);
    REQUIRE(original->png);
    auto failed = run(2, 4, 1);
    REQUIRE(failed);
    CHECK_FALSE(failed->png);
    // Even an interrupted or failed restoration must leave the worker
    // capable of encoding again from the immutable source raster.
    auto limited = run(3, -1, 1);
    REQUIRE(limited);
    CHECK_FALSE(limited->png);
    auto candidate = run(4, 1);
    REQUIRE(candidate);
    REQUIRE(candidate->png);
    CHECK(candidate->png->filters[1] == original->png->rows);
    CHECK(candidate->preview == original->preview);
    for (unsigned i = 5; i < 25; ++i) {
        Job change{ i, { }, Format::Png };
        change.pngFilter = i % 2 ? -1 : 4;
        worker.open(std::move(change));
    }
    auto restored = run(25, -1);
    REQUIRE(restored);
    REQUIRE(restored->png);
    CHECK(restored->size == original->size);
    CHECK(restored->png->chunks == original->png->chunks);
    CHECK(restored->png->filters == original->png->filters);
}

TEST_CASE("PNG overlap, replay, dynamic tables and damaged bytes")
{
    Memory file(vectorBytes("overlap.png"));
    Limits limits;
    limits.metadata = 2048;
    auto image = analyze(file, Format::Png, limits);
    REQUIRE(image.pngData);
    PngQuery q;
    q.pixel = { 39, 3, 3 };
    auto r = explainPng(*image.pngData, q);
    CHECK(r.replayed);
    REQUIRE(r.token.distance == 1);
    CHECK(r.token.output.length() == 126);
    CHECK(r.token.bits == Range{ 61, 78 });
    CHECK(r.fragments.size() == 3);
    CHECK(r.copied == Pixel{ 39, 3, 2 });
    CHECK(r.history.size() == 643);
    q.scanFrom = 100;
    auto page = explainPng(*image.pngData, q);
    REQUIRE(page.scan.size() == 96);
    CHECK(page.scan.front().at == 100);
    CHECK(page.scan.back().at == 195);
    CHECK(page.filtered == r.filtered);
    REQUIRE(page.pixelBytes.size() == 4);
    for (auto &byte : page.pixelBytes)
        CHECK(byte.producer.number == r.token.number);
    CHECK(page.fragments == r.fragments);
    q.scanFrom = UINT64_MAX;
    Memory dynamic(vectorBytes("trace.png"));
    auto large = analyze(dynamic);
    REQUIRE(large.pngData);
    q.pixel = { 2047, 1023, 3 };
    r = explainPng(*large.pngData, q);
    CHECK(r.filtered == large.png->filtered - 1);
    CHECK(!r.widths[0].empty());
    CHECK(r.history.size() == 32768);
    CHECK(r.construction.find("HLIT") != std::string::npos);
    for (auto name : { "adler.png", "worked.png" }) {
        auto bytes = vectorBytes(name);
        bool crc = std::string_view(name) == "worked.png";
        if (crc)
            bytes[42] ^= Byte{ 1 };
        Memory bad(bytes);
        auto damaged = analyze(bad);
        CHECK(damaged.status == Status::Integrity);
        CHECK(!damaged.pngData);
        CHECK(damaged.diagnostic.find(crc ? "CRC32" : "Adler-32") != std::string::npos);
    }
}

TEST_CASE("PNG sparse replay finds all eight producers across stored block boundaries")
{
    Memory file(vectorBytes("stored-rgba16.png"));
    Limits limits;
    limits.metadata = 2048;
    auto image = analyze(file, Format::Png, limits);
    REQUIRE(image.pngData);
    PngQuery q;
    for (unsigned i : { 0u, 3u, 7u }) {
        q.pixel = { 0, 0, i / 2, i % 2 };
        auto r = explainPng(*image.pngData, q);
        REQUIRE(r.error.empty());
        REQUIRE(r.pixelBytes.size() == 8);
        CHECK(r.token.number == i + 2);
        CHECK(r.channels == std::array<unsigned, 4>{ 0x1234, 0x5678, 0x9abc, 0xdef0 });
        for (unsigned j = 0; j < 8; ++j) {
            auto &t = r.pixelBytes[j].producer;
            CHECK(t.number == j + 2);
            CHECK(t.block == j + 2);
            CHECK(t.output == Range{ j + 1, j + 2 });
            CHECK(t.bits == Range{ 104 + 48 * j, 112 + 48 * j });
        }
        CHECK_FALSE(explainPng(*image.pngData, q).replayed);
    }
}
TEST_CASE("PNG token coverage distinguishes partial pixels from the displayed residual")
{
    Memory file(vectorBytes("overlap.png"));
    auto image = analyze(file);
    REQUIRE(image.pngData);
    PngQuery q;
    q.locate = Locate::Filtered;
    q.at = 260;
    q.left = 7;
    q.top = 3;
    q.width = 3;
    q.height = 1;
    auto r = explainPng(*image.pngData, q);
    REQUIRE(r.token.output == Range{ 260, 518 });
    REQUIRE(r.pixel.channel == 2);
    REQUIRE(r.tile.data.size() == 3 * PngTile::stride);
    CHECK(r.tile.data[PngTile::coverage] == Byte(PngTile::pixelCovered | PngTile::residualCovered));
    CHECK(r.tile.data[PngTile::stride + PngTile::coverage] == Byte(PngTile::pixelCovered));
    CHECK(r.tile.data[2 * PngTile::stride + PngTile::coverage] == Byte{ });
}

TEST_CASE("PNG block replays retain the first instruction across viewport tiles")
{
    Memory file(vectorBytes("trace.png"));
    Limits limits;
    limits.metadata = 2048;
    auto image = analyze(file, Format::Png, limits);
    REQUIRE(image.pngData);
    PngQuery q;
    q.pixel = { 2047, 1023, 3 };
    auto last = explainPng(*image.pngData, q);
    REQUIRE(last.replayed);
    REQUIRE(last.token.number > 25);
    q.locate = Locate::Block;
    q.at = 1;
    q.width = 512;
    q.height = 1;
    unsigned replays = 0;
    for (q.left = 0; q.left < 2048; q.left += 512) {
        ++q.request;
        auto tile = explainPng(*image.pngData, q);
        REQUIRE(tile.error.empty());
        CHECK(tile.tile.left == q.left);
        CHECK(tile.token.number == 1);
        CHECK(tile.token.output.begin == 0);
        replays += tile.replayed;
    }
    CHECK(replays == 1);
}

TEST_CASE("PNG empty stored blocks have no pixel or producer at the output end")
{
    Memory file(vectorBytes("empty-block.png"));
    auto image = analyze(file);
    REQUIRE(image.pngData);
    CHECK(image.png->blocks == 2);
    CHECK(image.png->tokens == 1);
    PngQuery q;
    q.locate = Locate::Block;
    q.at = 2;
    q.width = q.height = 2;
    auto empty = explainPng(*image.pngData, q);
    CHECK(empty.error.empty());
    CHECK(empty.blockOnly());
    CHECK(empty.token.block == 2);
    REQUIRE(empty.blocks.size() == 2);
    CHECK(empty.blocks.back().bits == Range{ 168, 208 });
    CHECK(empty.blocks.back().output == Range{ 14, 14 });
    CHECK(empty.construction.find("LEN") != std::string::npos);
    CHECK(empty.tile.data.size() == 4 * PngTile::stride);
    CHECK(empty.fragments.empty());
    CHECK(!empty.token.number);
    q.locate = Locate::Token;
    CHECK(!explainPng(*image.pngData, q).error.empty());
}

TEST_CASE("PNG block strip omits an unfinished neighbor until replay")
{
    // Sweep past block 2's opening and closing events. The exact metadata
    // cost of a codebook depends on the platform's standard library.
    Limits limits;
    limits.records = 0;
    bool missed = false, retained = false;
    for (limits.metadata = 2048; limits.metadata <= 6144; limits.metadata += 64) {
        CAPTURE(limits.metadata);
        Memory file(vectorBytes("empty-block.png"));
        auto image = analyze(file, Format::Png, limits);
        REQUIRE(image.pngData);
        REQUIRE(image.png->blocks == 2);
        PngQuery q;
        q.locate = Locate::Token;
        q.at = 1;
        auto first = explainPng(*image.pngData, q);
        REQUIRE(first.error.empty());
        if (first.replayed)
            continue;
        REQUIRE_FALSE(first.blocks.empty());
        CHECK(first.blocks.front().bits == Range{ 16, 168 });
        q.locate = Locate::Block;
        q.at = 2;
        auto second = explainPng(*image.pngData, q);
        REQUIRE(second.error.empty());
        REQUIRE(second.blockOnly());
        REQUIRE_FALSE(second.blocks.empty());
        CHECK(second.blocks.back().bits == Range{ 168, 208 });
        CHECK(second.blocks.back().output == Range{ 14, 14 });
        if (second.replayed) {
            missed = true;
            REQUIRE(first.blocks.size() == 1);
        } else {
            retained = true;
            REQUIRE(first.blocks.size() == 2);
            CHECK(first.blocks.back().bits == Range{ 168, 208 });
            break;
        }
    }
    CHECK(missed);
    CHECK(retained);
}

TEST_CASE("PNG final block includes padding across trace budgets")
{
    Limits limits;
    limits.records = 0;
    bool replayed = false, retained = false;
    // Include the interval where EOB fits but the following padding does not.
    for (limits.metadata = 7000; limits.metadata <= 11000; limits.metadata += 20) {
        CAPTURE(limits.metadata);
        Memory file(vectorBytes("worked3.png"));
        auto image = analyze(file, Format::Png, limits);
        REQUIRE(image.pngData);
        PngQuery q;
        q.at = 1;
        for (auto target : { Locate::Block, Locate::Token, Locate::Pixel }) {
            q.locate = target;
            auto answer = explainPng(*image.pngData, q);
            CAPTURE(answer.construction);
            REQUIRE(answer.error.empty());
            REQUIRE(answer.blocks.size() == 1);
            CHECK(answer.blocks.front().bits == Range{ 16, 138 });
            CHECK(answer.eob.begin == 131);
            CHECK(answer.eob.bits == "0000000");
            CHECK(answer.paddingBits.begin == 138);
            CHECK(answer.paddingBits.bits.size() == 6);
            CHECK(answer.construction.find("131–138 EOB") != std::string::npos);
            CHECK(answer.construction.find("138–144 Padding") != std::string::npos);
            if (target == Locate::Block) {
                replayed |= answer.replayed != 0;
                retained |= answer.replayed == 0;
            }
        }
    }
    CHECK(replayed);
    CHECK(retained);
}

TEST_CASE("PNG fragment map and interactive trace share the tree metadata budget")
{
    Limits l;
    l.metadata = 2 << 20;
    l.records = 4096;
    for (auto count : { 5000u, 60000u, 65534u }) {
        Memory file(fragmentedPng(count));
        auto image = analyze(file, Format::Png, l);
        CAPTURE(count, image.description, image.diagnostic);
        REQUIRE(image.status == Status::Complete);
        CHECK(image.preview.size() == count - 12);
        CHECK(image.extraMetadata + image.nodes.size() * (sizeof(Node) + 160) <= l.metadata);
        if (count == 65534) {
            CHECK_FALSE(image.pngData);
            CHECK(image.description.find("segment map exceeds metadata budget")
                  != std::string::npos);
            continue;
        }
        REQUIRE(image.pngData);
        CHECK(image.extraMetadata >= count * (sizeof(Range) + 2 * sizeof(Offset)));
        PngQuery q;
        q.locate = Locate::FileBit;
        q.at = (41 + 13 * (count - 5)) * 8 + 4;
        CHECK(std::ranges::none_of(image.nodes, [&](auto &n) { return n.bits.contains(q.at); }));
        auto answer = explainPng(*image.pngData, q);
        CHECK(answer.error.empty());
        CHECK(answer.pixel.x == count - 13);
        CHECK(answer.fragments.front().contains(q.at));
    }
}
