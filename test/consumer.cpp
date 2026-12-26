#include <dacoexec/seven_zip_decoder.hpp>
#include <dacoexec/tiff_decoder.hpp>
#include <dacoexec/flac_decoder.hpp>
#include <dacoexec/brotli_decoder.hpp>
#include <dacoexec/xz_decoder.hpp>
#include <dacoexec/lzma2_decoder.hpp>
#include <dacoexec/lzma_decoder.hpp>
#include <dacoexec/zstd_decoder.hpp>
#include <dacoexec/gif_decoder.hpp>
#include <dacoexec/qoi_decoder.hpp>
#include <dacoexec/png_decoder.hpp>
#include <dacoexec/tar_decoder.hpp>
#include <dacoexec/zip_decoder.hpp>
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
    static_assert(seven_zip::decoder_revision == 1);
    (void)std::make_unique<seven_zip::decoder>()->progress();
    static_assert(tiff::decoder_revision == 1);
    (void)std::make_unique<tiff::decoder>()->progress();
    static_assert(flac::decoder_revision == 1);
    (void)std::make_unique<flac::decoder>()->progress();
    static_assert(brotli::decoder_revision == 1);
    (void)std::make_unique<brotli::decoder>()->progress();
    static_assert(xz::decoder_revision == 1);
    (void)std::make_unique<xz::decoder>()->progress();
    static_assert(lzma2::decoder_revision == 1);
    (void)std::make_unique<lzma2::decoder>()->progress();
    static_assert(lzma::decoder_revision == 1);
    (void)std::make_unique<lzma::decoder>()->progress();
    static_assert(zstd::decoder_revision == 1);
    (void)std::make_unique<zstd::decoder>()->progress();
    static_assert(gif::decoder_revision == 1);
    (void)std::make_unique<gif::decoder>()->progress();
    static_assert(qoi::decoder_revision == 1);
    (void)std::make_unique<qoi::decoder>()->progress();
    static_assert(png::decoder_revision == 1);
    (void)std::make_unique<png::decoder>()->progress();
    static_assert(tar::decoder_revision == 1);
    (void)std::make_unique<tar::decoder>()->progress();
    static_assert(zip::decoder_revision == 1);
    (void)std::make_unique<zip::decoder>()->progress();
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
