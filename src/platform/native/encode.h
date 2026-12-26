#ifndef DACOVIEWER_ENCODE_H
#define DACOVIEWER_ENCODE_H
#include <dacoviewer/analysis.h>

namespace dacoviewer {
struct Candidate
{
    Format format;
    size_t block;
    Bytes wire{ };
    Status status = Status::Unsupported;
    Offset framing = 0;
    double milliseconds = 0;
};
Candidate encode(Source &source, Format format, size_t block, std::stop_token stop = { },
                 size_t cap = 4 << 20);
} // namespace dacoviewer
#endif
