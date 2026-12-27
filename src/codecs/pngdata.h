#ifndef DACOVIEWER_PNGDATA_H
#define DACOVIEWER_PNGDATA_H
#include <dacoviewer/png.h>
#include <dacoexec/png_decoder.hpp>
#include <dacoexec/trace.hpp>
#include <algorithm>
namespace dacoviewer {
struct PngPass
{
    unsigned id, x, y, dx, dy, width, height;
    Offset start, stride, row;
    Offset end() const { return start + stride * height; }
    Offset offset(Pixel p, unsigned depth, unsigned channels) const
    {
        return start + stride * ((p.y - y) / dy) + 1
                + (Offset((p.x - x) / dx) * channels + p.channel) * depth / 8 + p.byte;
    }
};
struct Codebook
{
    std::array<std::vector<uint8_t>, 3> widths;
    std::string construction;
};
struct PngTrace
{
    std::deque<Block> blocks;
    std::deque<Instruction> tokens;
    // Replay keeps adjacent producers even across intervening empty blocks.
    std::deque<Instruction> adjacent;
    std::deque<Codebook> tables;
    PngSummary totals;
    size_t remaining = 0;
    // Replay holds the current block and a small token neighborhood only.
    Locate target = Locate::Pixel;
    Offset at = 0;
    bool found = false;
    bool replay = false;
    bool complete = true;
    bool omittedPadding = false;
    void append(const dacoexec::trace::event &event);
    const Instruction *find(Locate by, Offset value) const;
};
struct PngData
{
    dacoexec::png::header header;
    std::vector<dacoexec::image::rgba8> palette;
    std::optional<dacoexec::png::transparent_sample> key;
    PngSummary summary;
    Offset plte = 0, alpha = 0, alphaCount = 0;
    Bytes raster, rows, wire;
    std::vector<PngPass> passes;
    std::vector<Range> segments;
    std::vector<Offset> starts, parents;
    PngTrace trace;
    std::unique_ptr<PngTrace> replay;
    const PngPass &pass(Pixel p) const;
    const PngPass &scan(Offset at) const;
    Pixel reverse(Offset at) const;
    unsigned residual(Offset at) const;
    bool reconstruct(StopToken stop);
    std::vector<Range> fragments(Range bits, std::vector<Range> *chunks = nullptr) const;
};
class IdatSource final : public Source
{
public:
    explicit IdatSource(const PngData &data) : m_data(data) { }
    Offset size() const override { return m_data.summary.zlib; }
    Read read(Offset at, std::span<Byte> target) override;

private:
    const PngData &m_data;
};
} // namespace dacoviewer
#endif
