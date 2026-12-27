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
        // One RGBA16 pixel, filter 0, each byte in a separate stored block.
        { "stored-rgba16.png",
          "89504e470d0a1a0a0000000d49484452000000010000000110060000004f8518ca"
          "0000003c494441547801000100feff00000100feff12000100feff34000100feff56"
          "000100feff78000100feff9a000100feffbc000100feffde010100fefff00da90439"
          "009cdf430000000049454e44ae426082" },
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
// Single stored block of zeros (one filter byte and a gray scanline).
// Every zlib byte occupies a separate IDAT to exhaust tree retention.
inline Bytes fragmentedPng(unsigned chunks)
{
    auto length = chunks - 11;
    auto width = length - 1;
    Bytes wire;
    wire.reserve(45 + chunks * 13);
    auto integer = [&](unsigned n) {
        for (auto shift : { 24, 16, 8, 0 })
            wire.push_back(Byte((n >> shift) & 255));
    };
    integer(0x89504e47);
    integer(0x0d0a1a0a);
    auto checksum = [&](size_t n) {
        unsigned crc = ~0u;
        for (auto byte : std::span(wire).last(n)) {
            crc ^= std::to_integer<unsigned>(byte);
            for (int bit = 0; bit < 8; ++bit)
                crc = (crc >> 1) ^ ((crc & 1) ? 0xedb88320u : 0u);
        }
        integer(~crc);
    };
    integer(13);
    integer(0x49484452);
    integer(width);
    integer(1);
    wire.push_back(Byte{ 8 });
    integer(0);
    checksum(17);
    auto fragment = [&](unsigned byte) {
        integer(1);
        integer(0x49444154);
        wire.push_back(Byte(byte & 255));
        checksum(5);
    };
    for (auto n : { 0x78u, 1u, 1u, length, length >> 8, ~length, ~length >> 8 })
        fragment(n);
    for (unsigned i = 0; i < length; ++i)
        fragment(0);
    for (auto n : { (length % 65521) >> 8, length % 65521, 0u, 1u })
        fragment(n);
    integer(0);
    integer(0x49454e44);
    checksum(4);
    return wire;
}
} // namespace dacoviewer
#endif
