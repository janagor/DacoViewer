#include <dacoexec/rle_decoder.hpp>
#include <array>
using namespace dacoexec;
static_assert(rle::decoder_revision == 1);
int main()
{
    rle::decoder decoder;
    std::array<std::byte, 4> scratch{ }, out{ };
    if (decoder.reset({ 4, 4 }, std::span(scratch).first(3)).has_value())
        return 1;
    if (!decoder.reset({ 4, 4 }, scratch).has_value())
        return 2;
    return decoder.step({ }, true, out, 32).has_value() ? 3 : 0;
}
