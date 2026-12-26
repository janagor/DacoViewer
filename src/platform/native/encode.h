#ifndef DACOVIEWER_ENCODE_H
#define DACOVIEWER_ENCODE_H
#include "../session.h"

namespace dacoviewer {
Candidate encode(Source &source, Format format, size_t block, std::stop_token stop = { },
                 size_t cap = 4 << 20);
} // namespace dacoviewer
#endif
