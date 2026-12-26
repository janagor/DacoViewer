#include <catch2/catch_test_macros.hpp>
#include <dacoviewer/range.h>

using namespace dacoviewer;

TEST_CASE("checked bit conversion")
{
    REQUIRE(bitCount(0) == 0);
    REQUIRE(bitCount(UINT64_MAX / 8) == UINT64_MAX - 7);
    REQUIRE(!bitCount(UINT64_MAX / 8 + 1));
}
