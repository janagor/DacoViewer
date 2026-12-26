#include <dacoviewer/analysis.h>
#include <emscripten.h>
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
    if(bytes.length!==count)return 0;
    HEAPU8.set(bytes,target);
    return 1;
 }catch(error){return 0;}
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

std::unique_ptr<Analysis> current;
std::unique_ptr<Source> input;
} // namespace
extern "C" {
EMSCRIPTEN_KEEPALIVE int inspect(unsigned format)
{
    if (!input || format > unsigned(Format::Gzip))
        return -1;
    Limits limits;
    limits.detailFrom = detail;
    limits.input = 16 << 20;
    limits.output = 32 << 20;
    limits.preview = 256 << 10;
    limits.records = 4096;
    limits.metadata = 2 << 20;
    current = std::make_unique<Analysis>(analyze(*input, Format(format), limits));
    return int(current->status);
}
EMSCRIPTEN_KEEPALIVE int openLocal(double size, unsigned format, double at)
{
    if (!(size >= 0 && size <= 9007199254740991.0 && at >= 0 && at <= size))
        return -1;
    detail = Offset(at);
    input = std::make_unique<Blob>(Offset(size));
    return inspect(format);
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
