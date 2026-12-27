#include "protocol.h"
#include "budgets.h"
#include <dacoviewer/analysis.h>
#include <emscripten.h>
#include <emscripten/stack.h>
#include <algorithm>
#include <memory>

using namespace dacoviewer;
namespace {
// clang-format off
EM_JS(int,readSlice,(double at,unsigned count, Byte *target),{
 try{
    const file=Module.file;
    if(!file || !Number.isSafeInteger(at) || at<0 || at>file.size || count>65536 || count>file.size-at)return 0;
    const bytes=new Uint8Array(new FileReaderSync().readAsArrayBuffer(file.slice(at,at+count)));
    if(bytes.length!==count){Module.readFailed=true;return 0;}
    HEAPU8.set(bytes,target);
    Module.copied += count;
    return 1;
 }catch(error){Module.readFailed=true;return 0;}
});
class Blob final:public Source{
public:
 explicit Blob(Offset size):m_size(size){}
 Offset size()const override{return m_size;}
 Read read(Offset at,std::span<Byte> target)override{
    if(at>m_size)return {ReadStatus::Error};
    auto count=std::min<Offset>(std::min<size_t>(target.size(),65536),m_size-at);
    if(count && !readSlice(double(at),unsigned(count),target.data()))return {ReadStatus::Error};
    return {count==target.size()?ReadStatus::Ready:count?ReadStatus::Short:ReadStatus::Eof,size_t(count)};
 }
private:
 Offset m_size;
};
// clang-format on
Offset detail = 0;
Limits requested = browserLimits();
double nextYield = 0;
unsigned stackSample = 0;
bool cancelled()
{
    stackSample = std::max(stackSample,
                           unsigned(emscripten_stack_get_base() - emscripten_stack_get_current()));
    if (emscripten_get_now() >= nextYield) {
        emscripten_sleep(0);
        nextYield = emscripten_get_now() + 12;
    }
    return EM_ASM_INT({ return Module.cancelled ? 1 : 0; }) != 0;
}

std::unique_ptr<Analysis> current;
std::unique_ptr<Source> input;
} // namespace
extern "C" {
EMSCRIPTEN_KEEPALIVE unsigned sampledStack()
{
    return stackSample;
}
EMSCRIPTEN_KEEPALIVE unsigned capabilities()
{
    return unsigned(formats().size());
}
EMSCRIPTEN_KEEPALIVE void options(unsigned unit, unsigned dictionary, unsigned lc, unsigned lp,
                                  unsigned pb, unsigned low, unsigned high)
{
    requested.unit = unit;
    requested.dictionary = dictionary;
    requested.lc = lc;
    requested.lp = lp;
    requested.pb = pb;
    requested.rawSize = (Offset(high) << 32) | low;
}
EMSCRIPTEN_KEEPALIVE int inspect(unsigned format)
{
    if (!input || format > capabilities())
        return -1;
    stackSample = 0;
    auto limits = requested;
    requested = browserLimits();
    current.reset();
    limits.detailFrom = detail;
    current = std::make_unique<Analysis>(
            analyze(*input, Format(format), limits, StopToken{ cancelled }));
    return int(current->status);
}
EMSCRIPTEN_KEEPALIVE int openLocal(double size, unsigned format, double at)
{
    if (!(size >= 0 && size <= 9007199254740991.0 && at >= 0 && at <= size
          && at < double(browserLimits().input)))
        return -1;
    detail = Offset(at);
    input = std::make_unique<Blob>(Offset(size));
    return inspect(format);
}
EMSCRIPTEN_KEEPALIVE int retryableChildRead()
{
    return current && current->status == Status::Io && current->childReadFailed;
}
EMSCRIPTEN_KEEPALIVE void closeLocal()
{
    current.reset();
    input.reset();
    detail = 0;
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

namespace {
protocol::Writer message;
}
extern "C" {
EMSCRIPTEN_KEEPALIVE unsigned pngQuery(const Byte *bytes, size_t size)
{
    if (!current || (!current->pngData && !current->qoiData) || size > 128)
        return 0;
    protocol::Reader reader{ std::span(bytes, size) };
    PngQuery q;
    protocol::query(reader, q);
    if (!reader.done())
        return 0;
    auto reply = current->qoiData ? explainQoi(*current->qoiData, q, StopToken{ cancelled })
                                  : explainPng(*current->pngData, q, StopToken{ cancelled });
    if (cancelled())
        return 0;
    message.bytes.clear();
    protocol::pngReply(message, reply);
    return message.bytes.size();
}
EMSCRIPTEN_KEEPALIVE const Byte *address()
{
    return message.bytes.data();
}
EMSCRIPTEN_KEEPALIVE unsigned packet(int index)
{
    if (!current)
        return 0;
    auto &a = *current;
    auto &out = message;
    out.bytes.clear();
    auto nodes = (a.nodes.size() + protocol::batchSize - 1) / protocol::batchSize;
    auto previews = (a.preview.size() + protocol::maxBytes - 1) / protocol::maxBytes;
    if (index == 0) {
        protocol::header(out, a);
        return int(protocol::Type::Header) + 1;
    }
    size_t slot = unsigned(index - 1);
    if (slot < nodes) {
        auto start = slot * protocol::batchSize;
        for (size_t i = start; i < std::min(a.nodes.size(), start + protocol::batchSize); ++i)
            protocol::record(out, a.nodes[i]);
        return int(protocol::Type::Records) + 1;
    }
    if (slot - nodes < previews) {
        auto start = (slot - nodes) * protocol::maxBytes;
        out.raw(a.preview.data() + start, std::min(protocol::maxBytes, a.preview.size() - start));
        return int(protocol::Type::Preview) + 1;
    }
    return int(protocol::Type::Complete) + 1;
}
EMSCRIPTEN_KEEPALIVE unsigned packetSize()
{
    return message.bytes.size();
}
}
