#ifndef DACOVIEWER_QOIDATA_H
#define DACOVIEWER_QOIDATA_H
#include <dacoviewer/qoi.h>

namespace dacoviewer {
struct QoiCursor
{
    Offset file = 14, pixel = 0, packet = 0;
};
struct QoiState : QoiCursor
{
    QoiCursor stripStart;
    unsigned previous = 255;
    std::array<QoiSlot, 64> cache{ };
};
struct QoiData
{
    unsigned width = 0, height = 0;
    QoiSummary summary;
    Bytes wire, raster;
    std::vector<QoiState> checkpoints;
};
struct Inspection;
void traceQoi(Inspection &s, unsigned channels);
} // namespace dacoviewer
#endif
