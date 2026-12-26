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
    { "two.zip", Format::Zip, 2, 4 },     { "wide.zip", Format::Zip, 2, 4 },
    { "sample.tar", Format::Tar, 1, 4 },  { "sample.qoi", Format::Qoi, 0, 6 },
    { "split.png", Format::Png, 0, 6 },   { "sample.gif", Format::Gif, 2, 8 },
    { "sample.tif", Format::Tiff, 2, 6 },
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
