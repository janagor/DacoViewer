#include <dacoviewer/analysis.h>
#include <emscripten.h>
#include <algorithm>
#include <memory>

using namespace dacoviewer;
namespace {
std::unique_ptr<Analysis> current;
std::unique_ptr<Source> input;
} // namespace
extern "C" {
EMSCRIPTEN_KEEPALIVE int inspect(unsigned format)
{
    if (!input || format > unsigned(Format::Gzip))
        return -1;
    Limits limits;
    limits.input = 16 << 20;
    limits.output = 32 << 20;
    limits.preview = 256 << 10;
    limits.records = 4096;
    limits.metadata = 2 << 20;
    current = std::make_unique<Analysis>(analyze(*input, Format(format), limits));
    return int(current->status);
}
EMSCRIPTEN_KEEPALIVE int fixture(const Byte *bytes, size_t size, unsigned format)
{
    if (size > 65536)
        return -1;
    input = std::make_unique<Memory>(Bytes(bytes, bytes + size));
    return inspect(format);
}
EMSCRIPTEN_KEEPALIVE unsigned delivered()
{
    return current ? unsigned(current->delivered) : 0;
}
EMSCRIPTEN_KEEPALIVE unsigned verified()
{
    return current ? unsigned(current->verified) : 0;
}
}
