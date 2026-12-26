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
