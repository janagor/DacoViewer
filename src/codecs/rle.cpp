#include "driver.h"
#include <dacoexec/rle_decoder.hpp>

namespace dacoviewer {
void decodeDrl(Source &source, Analysis &a, const Limits &limits, std::stop_token stop)
{
    using namespace dacoexec::rle;
    static_assert(decoder_revision == 1);
    if (!limits.frame || limits.frame > 16u << 20)
        return a.fail(Status::Limit, "Unsupported frame budget");
    Bytes workspace(decoder::workspace_size(limits.frame));
    decoder codec;
    auto reset = codec.reset({ limits.frame, limits.output }, workspace);
    if (auto error = reset.error_if())
        return codecError(a, *error);
    drive(source, a, limits, stop, codec, [&](auto... args) { return codec.step(args...); });
}
} // namespace dacoviewer
