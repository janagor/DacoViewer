#ifndef DACOVIEWER_SPARSE_H
#define DACOVIEWER_SPARSE_H
#include "vectors.h"
#include <algorithm>

namespace dacoviewer {
// Insert a 4 GiB hole before the second ZIP local header or BigTIFF strips.
// Both native and wasm32 exercise the same virtual file without allocating it.
class Sparse final : public Source
{
public:
    static constexpr Offset gap = Offset{ 1 } << 32;
    explicit Sparse(Format format)
        : wire(vectorBytes(format == Format::Zip ? "wide.zip" : "wide.tif")),
          prefix(format == Format::Zip ? 39u : 16u)
    {
        if (format == Format::Zip) {
            // Expand only the second local offset in a ZIP64 extra field.
            wire[129 + 30] = Byte{ 12 };
            std::fill_n(wire.begin() + 129 + 42, 4, Byte{ 255 });
            wire.insert(wire.begin() + 179, 12, Byte{ });
            wire[179] = Byte{ 1 };
            wire[181] = Byte{ 8 };
            wire[183] = Byte{ 39 };
            wire[187] = Byte{ 1 };
            wire[191 + 40] = Byte{ 112 }; // Central directory size.
            wire[191 + 48 + 4] = Byte{ 1 }; // Directory above 4 GiB.
            wire[247 + 8] = Byte{ 191 }; // ZIP64 locator.
            wire[247 + 8 + 4] = Byte{ 1 };
        } else {
            // Big-endian IFD, strip and two indirect rational arrays.
            for (auto pos : { 8u, 164u, 324u, 344u })
                wire[pos + 3] = Byte{ 1 };
        }
    }
    Offset size() const override { return gap + wire.size(); }
    Read read(Offset at, std::span<Byte> target) override
    {
        if (at > size())
            return { ReadStatus::Error };
        if (at >= gap && failure)
            return { *failure };
        auto count = size_t(std::min<Offset>({ target.size(), size() - at, 113 }));
        for (size_t i = 0; i < count; ++i) {
            auto pos = at + i;
            target[i] = pos < prefix      ? wire[size_t(pos)]
                    : pos >= gap + prefix ? wire[size_t(pos - gap)]
                                          : Byte{ };
        }
        total += count;
        return { count == target.size() ? ReadStatus::Ready : ReadStatus::Short, count };
    }
    Offset total = 0;
    std::optional<ReadStatus> failure;

private:
    Bytes wire;
    size_t prefix;
};
} // namespace dacoviewer
#endif
