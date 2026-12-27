#include <dacoviewer/qoi.h>
#include <cstdlib>

using namespace dacoviewer;
extern "C" int LLVMFuzzerTestOneInput(const uint8_t *input, size_t size)
{
    if (size > 65536)
        return 0;
    auto data = std::as_bytes(std::span(input, size));
#ifdef FUZZ_expanded
    if (!size)
        return 0;
    data = data.subspan(1);
#endif
    Memory source(Bytes(data.begin(), data.end()));
#ifdef FUZZ_cursor
    if (size >= 2) {
        Cursor cursor(source, input[0] % 8);
        auto start = cursor.position();
        unsigned width = input[1] % 66;
        auto result = cursor.bits(width, Order::Lsb, Order::Msb);
        if (cursor.position() != start + (result ? width : 0))
            std::abort();
    }
#else
    Limits limits;
    limits.output = 1 << 20;
    limits.frame = 1 << 20;
    limits.records = 4096;
    limits.page = 257;
    Format format = Format::Auto;
#  if defined(FUZZ_expanded)
    limits.unit = (input[0] >> 5) % 3;
    limits.dictionary = 4096;
    if ((input[0] & 31) < 16)
        format = Format(unsigned(Format::Zip) + (input[0] & 31));
#  elif defined(FUZZ_qoi)
    format = Format::Qoi;
#  elif defined(FUZZ_png)
    format = Format::Png;
#  elif defined(FUZZ_decoder)
    format = Format::Drl;
#  elif defined(FUZZ_deflate)
    format = Format::Deflate;
#  elif defined(FUZZ_gzip)
    format = Format::Gzip;
#  endif
    auto result = analyze(source, format, limits);
#  if defined(FUZZ_qoi)
    if (result.qoiData) {
        PngQuery q;
        q.pixel = { result.width - 1, result.height - 1, result.qoi->channels - 1 };
        q.width = q.height = 1;
        auto last = explainQoi(*result.qoiData, q);
        if (!last.qoi || last.qoi->packet.file.end != size - 8
            || last.qoi->packet.pixels.end != Offset(result.width) * result.height)
            std::abort();
        q.locate = Locate::FileBit;
        q.at = (size - 8) * 8 - 1;
        auto back = explainQoi(*result.qoiData, q);
        if (!back.qoi || last.qoi->before != back.qoi->before
            || last.qoi->packet != back.qoi->packet)
            std::abort();
    }
#  elif defined(FUZZ_png)
    if (result.pngData) {
        PngQuery q;
        q.pixel = { result.width - 1, result.height - 1, result.png->channels - 1,
                    unsigned(result.png->depth == 16) };
        q.width = q.height = 16;
        auto reply = explainPng(*result.pngData, q);
        if (reply.filtered >= result.png->filtered || !reply.token.output.contains(reply.filtered))
            std::abort();
        for (auto part : reply.fragments) {
            q.locate = Locate::FileBit;
            q.at = part.begin;
            if (explainPng(*result.pngData, q).token.sequence != reply.token.sequence)
                std::abort();
        }
    }
#  endif
    if (result.delivered > limits.output || result.verified > result.delivered
        || result.nodes.size() > limits.records)
        std::abort();
    for (auto &node : result.nodes)
        if (node.bits.end > data.size() * 8 || node.bits.begin > node.bits.end
            || (node.verified && node.output.end > result.verified))
            std::abort();
#endif
    return 0;
}
