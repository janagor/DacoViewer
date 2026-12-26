#include <catch2/catch_test_macros.hpp>
#include <dacoviewer/range.h>

using namespace dacoviewer;

TEST_CASE("checked bit conversion")
{
    STATIC_REQUIRE(bitCount(0) == 0);
    STATIC_REQUIRE(bitCount(UINT64_MAX / 8) == UINT64_MAX - 7);
    STATIC_REQUIRE(!bitCount(UINT64_MAX / 8 + 1));
}
