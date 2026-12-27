#ifndef DACOVIEWER_PNG_H
#define DACOVIEWER_PNG_H
#include <dacoviewer/analysis.h>

namespace dacoviewer {
// Coordinates are always in the final, unscaled raster. No model or tree indexes.
struct Pixel
{
    unsigned x = 0, y = 0, channel = 0, byte = 0;
    bool operator==(const Pixel &) const = default;
};
struct PngSummary
{
    unsigned depth = 0, channels = 0, indexed = 0, adam = 0;
    Offset raster = 0, filtered = 0, zlib = 0, rows = 0, tokens = 0, blocks = 0, chunks = 0;
    std::array<Offset, 5> filters{ };
    std::array<Offset, 3> types{ };
};
enum class Locate : unsigned {
    Pixel,
    Row,
    Token,
    Block,
    Filtered,
    FileBit,
    Raster,
    Sequence,
    Hover
};
struct PngQuery
{
    Offset generation = 0, run = 0, request = 0;
    Pixel pixel;
    Locate locate = Locate::Pixel;
    Offset at = 0;
    unsigned left = 0, top = 0, width = 0, height = 0, step = 1;
    unsigned groupWidth = 1, groupHeight = 1;
    Offset scanFrom = UINT64_MAX; // Follow the selection unless browsing a byte page.
    bool operator==(const PngQuery &) const = default;
};
struct ScanByte
{
    Offset at = 0, row = 0;
    unsigned value = 0, channel = 0, byte = 0, marker = 0, pass = 0, line = 0;
};
struct BitField
{
    Offset begin = 0;
    std::string bits;
    std::vector<Range> fragments;
};
struct Neighbor
{
    unsigned sample = 0, rgba = 0;
    std::array<unsigned, 4> channels{ };
};
struct Instruction
{
    Offset number = 0, sequence = 0, block = 0;
    Range output{ }, bits{ }, code{ }, distanceCode{ };
    unsigned distance = 0, symbol = 0, distanceSymbol = 0;
};
struct PixelByte
{
    Offset at = 0;
    unsigned prediction = 0, residual = 0, result = 0;
    Instruction producer;
};
struct Block
{
    Offset number = 0;
    Range bits{ }, output{ };
    unsigned type = 0;
};
struct PngTile
{
    // RGBA8 followed by up to four residuals in stored channel order.
    static constexpr unsigned residual = 4, pass = 8, coverage = 9, stride = 10;
    // The raster marks any produced byte, while the residual pane follows
    // just the displayed channel and byte.
    static constexpr unsigned pixelCovered = 1, residualCovered = 2;
    unsigned left = 0, top = 0, width = 0, height = 0, step = 1;
    Bytes data;
};
struct QoiStep;
struct PngReply
{
    // The image worker shares the raster, neighborhood and selection envelope.
    std::shared_ptr<QoiStep> qoi;
    Offset generation = 0, run = 0, request = 0;
    Pixel pixel;
    unsigned sample = 0, rgba = 0, shift = 0, padding = 0;
    unsigned pass = 0, col = 0, line = 0, dx = 0, dy = 0, distance = 0;
    Offset sequence = 0;
    Offset row = 0, marker = 0, filtered = 0, raster = 0;
    unsigned filter = 0, left = 0, above = 0, corner = 0, prediction = 0, residual = 0, result = 0;
    std::array<Offset, 5> scores{ };
    unsigned adaptive = 0, isMarker = 0, replayed = 0;
    std::string colors, construction, ribbon, error;
    std::array<std::vector<uint8_t>, 3> widths;
    Instruction token;
    Pixel copied;
    unsigned copiedMarker = 0;
    Offset historyStart = 0;
    Bytes history;
    std::vector<Range> fragments, intervals;
    // Physical IDAT byte extents for exact links even when tree records ran out.
    std::vector<Range> chunks;
    std::vector<ScanByte> scan;
    std::vector<PixelByte> pixelBytes; // All stored bytes, independent of the scan page.
    std::vector<Instruction> tokens;
    std::vector<Block> blocks;
    PngTile tile;
    std::array<Neighbor, 25> neighborhood{ };
    std::array<unsigned, 4> channels{ };
    BitField header, eob, paddingBits;
    // A block without any output still has a header, boundaries and codebook.
    bool blockOnly() const { return token.block != 0 && token.number == 0; }
};
PngReply explainPng(PngData &data, const PngQuery &query, StopToken stop = { });
#ifndef __EMSCRIPTEN__
Analysis encodePng(const PngData &data, unsigned filter, const Limits &limits, StopToken stop,
                   Offset generation, Bytes &file, double &milliseconds);
#endif
} // namespace dacoviewer
#endif
