#include <catch2/catch_test_macros.hpp>
#include <dacoviewer/range.h>

using namespace dacoviewer;

TEST_CASE("checked bit conversion")
{
    REQUIRE(bitCount(0) == 0);
    REQUIRE(bitCount(UINT64_MAX / 8) == UINT64_MAX - 7);
    REQUIRE(!bitCount(UINT64_MAX / 8 + 1));
}

#include <dacoviewer/source.h>
TEST_CASE("bounded source and nested slices")
{
    Memory memory({ Byte{ 1 }, Byte{ 2 }, Byte{ 3 } });
    auto outer = Slice::make(memory, 1, 2);
    auto inner = Slice::make(*outer, 1, 1);
    Byte data[4]{ };
    CHECK(inner->read(0, data).status == ReadStatus::Short);
    CHECK(data[0] == Byte{ 3 });
    CHECK(inner->read(1, data).status == ReadStatus::Eof);
    CHECK(inner->read(1, { }).status == ReadStatus::Ready);
    CHECK_FALSE(Slice::make(memory, 1, UINT64_MAX));
    CHECK_FALSE(Slice::make(memory, 1ULL << 33, 1));
}
