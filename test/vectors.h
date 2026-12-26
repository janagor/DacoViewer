#ifndef DACOVIEWER_VECTORS_H
#define DACOVIEWER_VECTORS_H
#include <dacoviewer/analysis.h>
#include <charconv>
namespace dacoviewer {
struct Example
{
    std::string_view name;
    Format format;
    unsigned unit;
    size_t length;
    Format mode = Format::Auto;
};
constexpr Example examples[] = {
    { "two.zip", Format::Zip, 2, 4 },
    { "wide.zip", Format::Zip, 2, 4 },
    { "override.tar", Format::Tar, 1, 4 },
    { "sample.tar", Format::Tar, 1, 4 },
    { "tiles.tif", Format::Tiff, 1, 102 },
    { "palette.png", Format::Png, 0, 1 },
    { "key.png", Format::Png, 0, 12 },
    { "gray.png", Format::Png, 0, 4 },
    { "sample.qoi", Format::Qoi, 0, 6 },
    { "mixed.qoi", Format::Qoi, 0, 28 },
    { "split.png", Format::Png, 0, 6 },
    { "sample.gif", Format::Gif, 2, 8 },
    { "sample.tif", Format::Tiff, 2, 6 },
    { "sample.zst", Format::Zstd, 0, 4 },
    { "sample.lzma", Format::Lzma, 0, 4, Format::Lzma },
    { "raw1", Format::RawLzma, 0, 4, Format::RawLzma },
    { "raw2", Format::Lzma2, 0, 4, Format::Lzma2 },
    { "sample.xz", Format::Xz, 0, 4 },
    { "sample.br", Format::Brotli, 0, 4, Format::Brotli },
    { "sample.flac", Format::Flac, 0, 8 },
    { "dispose.gif", Format::Gif, 3, 8 },
    { "frames.zst", Format::Zstd, 2, 4 },
    { "streams.xz", Format::Xz, 2, 4 },
    { "stereo.flac", Format::Flac, 0, 8 },
    { "copy.7z", Format::SevenZip, 1, 4 },
    { "sample.7z", Format::SevenZip, 2, 4 },
    { "adam.png", Format::Png, 0, 6 },
    { "wide.tif", Format::Tiff, 1, 6 },
    { "packed.tif", Format::Tiff, 1, 6 },
    { "flate.tif", Format::Tiff, 1, 6 },
    { "unchecked.xz", Format::Xz, 0, 4 },
    { "delta.xz", Format::Xz, 0, 4 },
    { "signed.zip", Format::Zip, 1, 4 },
    { "unsigned.zip", Format::Zip, 1, 4 },
    { "wrapped.tgz", Format::TarGzip, 1, 4, Format::TarGzip },
    { "wrapped.tbz", Format::TarBzip, 1, 4, Format::TarBzip },
    { "folder.zip", Format::Zip, 2, 4 },
    { "alpha.png", Format::Png, 0, 8 },
    { "interlace.gif", Format::Gif, 1, 32 },
    { "background.gif", Format::Gif, 3, 8 },
    { "power.xz", Format::Xz, 0, 8 },
    { "reset.lzma2", Format::Lzma2, 0, 128, Format::Lzma2 },
    { "compressed.zst", Format::Zstd, 0, 64 },
    { "compressed.br", Format::Brotli, 0, 64, Format::Brotli },
    { "variable.flac", Format::Flac, 0, 72 },
    { "legacy.7z", Format::SevenZip, 1, 4 },
    { "empty.tar", Format::Tar, 2, 0 },
    { "separate.7z", Format::SevenZip, 4, 4 },
};
inline Bytes vectorBytes(std::string_view name)
{
    static constexpr std::pair<std::string_view, std::string_view> files[] = {
#include "vectors.inc"
    };
    Bytes bytes;
    for (auto [path, hex] : files)
        if (path == name) {
            for (size_t i = 0; i < hex.size(); i += 2) {
                unsigned value = 0;
                auto at = hex.data() + i;
                std::from_chars(at, at + 2, value, 16);
                bytes.push_back(Byte(value));
            }
        }
    return bytes;
}
} // namespace dacoviewer
#endif
