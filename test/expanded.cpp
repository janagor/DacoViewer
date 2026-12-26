#include "vectors.h"
#include <catch2/catch_test_macros.hpp>
#include <algorithm>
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
