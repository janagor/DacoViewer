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
