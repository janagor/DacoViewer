#ifndef DACOVIEWER_RANGE_H
#define DACOVIEWER_RANGE_H

#include <cstdint>
#include <optional>

namespace dacoviewer {
using Offset = std::uint64_t;
/*! Converts \a bytes to a bit count. Returns an empty optional on overflow. */
constexpr std::optional<Offset> bitCount(Offset bytes)
{
    if (bytes > UINT64_MAX / 8)
        return { };
    return bytes * 8;
}
} // namespace dacoviewer
#endif
