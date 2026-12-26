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
        CHECK(inspect(Bytes(data.begin(), data.begin() + n)).status == Status::Truncated);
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
