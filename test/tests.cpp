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

#include <dacoviewer/cursor.h>
TEST_CASE("transactional bit windows")
{
    Bytes bytes{ Byte{ 0x12 }, Byte{ 0x34 }, Byte{ 0xfb }, Byte{ 0xa5 }, Byte{ 0xa2 },
                 Byte{ 0 },    Byte{ 1 },    Byte{ 2 },    Byte{ 3 } };
    Memory memory(bytes);
    for (auto direction : { Order::Msb, Order::Lsb })
        for (auto numeric : { Order::Msb, Order::Lsb })
            for (unsigned start = 0; start < 8; ++start)
                for (unsigned width = 0; width <= 64; ++width) {
                    Cursor cursor(memory, start);
                    Offset expected = 0;
                    for (unsigned i = 0; i < width; ++i) {
                        unsigned at = start + (numeric == Order::Msb ? i : width - 1 - i);
                        auto mask = direction == Order::Msb ? 128u >> (at % 8) : 1u << (at % 8);
                        expected = expected * 2
                                + ((std::to_integer<unsigned>(bytes[at / 8]) & mask) != 0);
                    }
                    REQUIRE(cursor.bits(width, direction, numeric) == expected);
                    REQUIRE(cursor.position() == start + width);
                }
    Cursor cursor(memory);
    CHECK(cursor.field(2, std::endian::little) == 0x3412);
    CHECK(!cursor.bits(65, Order::Lsb, Order::Msb));
    CHECK(!cursor.bits(64, Order::Lsb, Order::Msb));
    CHECK(cursor.position() == 16);
    Cursor big(memory);
    CHECK(big.field(2, std::endian::big) == 0x1234);
}

#include "file.h"
#include <fstream>
TEST_CASE("native pages evict and invalidate on shrink")
{
    constexpr Offset end = 1ULL << 32;
    auto path = "test-sparse.bin";
    {
        std::ofstream file(path, std::ios::binary);
        file.seekp(end - 1);
        file << "AB";
        REQUIRE(file.good());
    }
    auto file = openFile(path, 1);
    REQUIRE(file);
    Cursor cursor(*file, (end - 1) * 8);
    CHECK(cursor.field(2, std::endian::big) == 0x4142);
    Byte data[4]{ };
    CHECK(file->read(0, data).count == 4);
    CHECK(file->read(end, data).count == 1);
    CHECK(data[0] == Byte{ 66 });
    std::filesystem::resize_file(path, 1);
    CHECK(file->read(0, data).status == ReadStatus::Error);
    file.reset();
    REQUIRE(openFile(path)->size() == 1);
    std::filesystem::remove(path);
    CHECK_FALSE(openFile(path));
}
