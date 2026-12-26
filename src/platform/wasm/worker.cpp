#include "worker.h"
#include "protocol.h"
#include <emscripten.h>
namespace dacoviewer {
// clang-format off
EM_JS(void, startWorker, (), {
    const bridge = Module.viewer = {state:0, queue:[]};
    try {
        const worker = bridge.worker = new Worker("analysis-worker.js");
        worker.onerror = () => bridge.state = -1;
        worker.onmessage = ({ data }) =>
        {
            if (data.version !== 1 || data.type === "error") {
                bridge.state = -1;
                return;
            }
            if(data.type==="batch" && bridge.id===data.id){
                if(bridge.queue.length>=4 || !(data.bytes instanceof Uint8Array) || data.bytes.length>65536){
                    bridge.state=-1;
                    return;
                }
                bridge.queue.push(data);
            }
            if (data.type === "ready")
                bridge.state = data.codecs === 4 ? 1 : -1;
        };
    } catch (e) {
        bridge.state = -1;
    }
});
Worker::Worker()
{
    startWorker();
}
Worker::~Worker()
{
    EM_ASM({ Module.viewer.worker ?.terminate(); });
}
bool Worker::ready() const
{
    return EM_ASM_INT({ return Module.viewer.state === 1; });
}
bool Worker::failed() const
{
    return EM_ASM_INT({ return Module.viewer.state < 0; });
}
EM_JS(void,chooseLocal,(),{
 const bridge=Module.viewer;
 const picker=document.createElement('input');
 picker.type='file';
 picker.hidden=true;
 document.body.appendChild(picker);
 picker.oncancel=()=>picker.remove();
 picker.onchange=()=>{
    picker.remove();
    if(!picker.files.length)return;
    const file=picker.files[0];
    if(!Number.isSafeInteger(file.size)){bridge.state=-1;return;}
    bridge.file=file;
    bridge.pending=true;
 };
 picker.click();
});
void Worker::pick(){chooseLocal();}
bool Worker::picked(){
 return EM_ASM_INT({
    const viewer=Module.viewer;
    if(!viewer.pending)return 0;
    viewer.pending=false;
    return 1;
 });
}

EM_JS(void, submit,(const char *id,int mode,double detail),{
    const bridge=Module.viewer;
    bridge.id=UTF8ToString(id);
    bridge.queue=[];
    bridge.worker.postMessage({type:"open",version:1,id:bridge.id,file:bridge.file,format:mode,detail});
});
void Worker::open(Job job){
    m_generation=job.generation;m_pending.reset();
    submit(std::to_string(job.generation).c_str(),int(job.format),double(job.limits.detailFrom));
}
void Worker::cancel(){
    EM_ASM({
        const bridge=Module.viewer;
        bridge.file=null;
        bridge.queue=[];
        bridge.worker?.postMessage({type:"cancel",id:bridge.id,version:1});
        bridge.id="";
    });
}
EM_JS(int,receive,(Byte* target,unsigned *size,double *offset),{
    const bridge=Module.viewer;
    const data=bridge.queue.shift();
    if(!data)return 0;
    HEAPU8.set(data.bytes,target);
    HEAPU32[size>>2]=data.bytes.length;
    HEAPF64[offset>>3]=data.offset;
    if(data.kind>0 && data.kind<4)
        bridge.worker.postMessage({type:"credit",id:bridge.id,version:1});
    return data.kind;
});
EM_JS(void,request,(double offset),{
 const bridge=Module.viewer;
 bridge.worker.postMessage({type:"page",id:bridge.id,version:1,offset});
});
// clang-format on
bool Worker::page(Offset generation, Offset offset)
{
    if (generation != m_generation || offset > 9007199254740991ULL)
        return false;
    request(double(offset));
    return true;
}
std::optional<Reply> Worker::poll()
{
    unsigned size = 0;
    double offset = 0;
    int kind = receive(m_buffer.data(), &size, &offset);
    if (!kind)
        return { };
    auto bytes = std::span(m_buffer).first(size);
    protocol::Reader reader{ bytes };
    auto failure = [this]() -> std::optional<Reply> {
        m_pending.reset();
        auto error = std::make_shared<Analysis>();
        error->generation = m_generation;
        error->fail(Status::Internal, "Invalid worker message");
        return Reply{ Snapshot(error) };
    };
    switch (protocol::Type(kind - 1)) {
    case protocol::Type::Page:
        if (!(offset >= 0 && offset <= 9007199254740991.0))
            return failure();
        return Reply{ PageReply{ m_generation, Offset(offset),
                                 Bytes(bytes.begin(), bytes.end()) } };
    case protocol::Type::Header:
        m_pending = std::make_shared<Analysis>();
        protocol::header(reader, *m_pending);
        if (!reader.done() || !bitCount(m_pending->size)
            || m_pending->verified > m_pending->delivered)
            return failure();
        m_pending->generation = m_generation;
        break;
    case protocol::Type::Records:
        if (!m_pending)
            return failure();
        for (unsigned i = 0; i < protocol::batchSize && !reader.bytes.empty(); ++i) {
            Node n;
            protocol::record(reader, n);
            if (!reader.ok || n.id != m_pending->nodes.size() + 1 || n.id > 4096 || n.parent >= n.id
                || n.bits.begin > n.bits.end || n.bits.end > m_pending->size * 8
                || n.output.begin > n.output.end)
                return failure();
            m_pending->nodes.push_back(std::move(n));
        }
        if (!reader.done())
            return failure();
        break;
    case protocol::Type::Preview:
        if (!m_pending
            || m_pending->preview.size() + size > std::min<Offset>(m_pending->delivered, 256 << 10))
            return failure();
        m_pending->preview.insert(m_pending->preview.end(), bytes.begin(), bytes.end());
        break;
    case protocol::Type::Complete: {
        if (!m_pending)
            return failure();
        Snapshot snapshot = std::move(m_pending);
        return Reply{ snapshot };
    }
    default:
        return failure();
    }
    return { };
}
} // namespace dacoviewer
