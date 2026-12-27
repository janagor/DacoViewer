#ifndef DACOVIEWER_QOI_H
#define DACOVIEWER_QOI_H
#include <dacoviewer/png.h>

namespace dacoviewer {
enum class QoiOp : unsigned { Index, Diff, Luma, Run, RGB, RGBA };
struct QoiSummary
{
    unsigned channels = 0, colorspace = 0;
    Offset packets = 0, runPixels = 0;
    std::array<Offset, 6> counts{ };
};
struct QoiSlot
{
    unsigned rgba = 0; // 0xRRGGBBAA, even for an RGB raster
    Offset origin = UINT64_MAX;
    bool operator==(const QoiSlot &) const = default;
};
struct QoiPacket
{
    QoiOp op{ };
    Offset number = 0; // zero based
    Range file, pixels;
    std::array<uint8_t, 5> bytes{ };
    bool operator==(const QoiPacket &) const = default;
};
struct QoiStep
{
    QoiPacket packet;
    std::vector<QoiPacket> neighbors;
    std::array<QoiSlot, 64> before{ };
    unsigned previous = 255, current = 0, write = 0;
    std::array<int, 3> delta{ };
    Offset replayFrom = 0;
    QoiSlot written() const { return { current, packet.pixels.end - 1 }; }
};
// Locate::Token uses a zero-based packet number. FileBit uses physical file bits.
// Sequence addresses scan-order pixels. Raster addresses stored sample bytes.
PngReply explainQoi(const QoiData &data, const PngQuery &query, StopToken stop = { });
#ifndef __EMSCRIPTEN__
Analysis encodeQoi(const QoiData &data, const Limits &limits, StopToken stop, Offset generation,
                   Bytes &file);
#endif
} // namespace dacoviewer
#endif
