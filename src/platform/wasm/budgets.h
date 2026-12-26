#ifndef DACOVIEWER_WASM_BUDGETS_H
#define DACOVIEWER_WASM_BUDGETS_H
#include <dacoviewer/analysis.h>

namespace dacoviewer {
constexpr Limits browserLimits()
{
    Limits limits;
    limits.input = 16 << 20;
    limits.output = 32 << 20;
    limits.preview = 256 << 10;
    limits.records = 4096;
    limits.metadata = 2 << 20;
    return limits;
}
} // namespace dacoviewer
#endif
