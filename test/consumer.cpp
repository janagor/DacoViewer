#include <dacoexec/rle_decoder.hpp>
#include <array>
using namespace dacoexec;
#include "../src/codecs/collector.h"
#include <dacoexec/deflate_decoder.hpp>
#include <dacoexec/gzip_decoder.hpp>
#include <dacoexec/zlib_decoder.hpp>
#include <memory>
static_assert(deflate::decoder_revision == 1 && gzip::decoder_revision == 1
              && zlib::decoder_revision == 1);
template <typename Decoder>
bool observes()
{
    auto codec = std::make_unique<Decoder>();
    auto collector = std::make_unique<dacoviewer::Collector>();
    std::array<std::byte, 4> output{ };
    if (!codec->reset({ 10 }).has_value())
        return false;
    auto step = codec->step({ }, false, output, 1, *collector);
    if (!step.has_value() || codec->step({ }, false, output, 1).has_value())
        return false;
    if (!codec->reset({ 10 }).has_value())
        return false;
    return codec->step({ }, false, output, 1).has_value();
}
static_assert(rle::decoder_revision == 1);
int main()
{
    if (!observes<deflate::decoder>() || !observes<gzip::decoder>() || !observes<zlib::decoder>())
        return 4;
    rle::decoder decoder;
    std::array<std::byte, 4> scratch{ }, out{ };
    if (decoder.reset({ 4, 4 }, std::span(scratch).first(3)).has_value())
        return 1;
    if (!decoder.reset({ 4, 4 }, scratch).has_value())
        return 2;
    return decoder.step({ }, true, out, 32).has_value() ? 3 : 0;
}
