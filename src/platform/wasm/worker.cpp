#include "worker.h"
#include "protocol.h"
#include <emscripten.h>
#include <algorithm>
namespace dacoviewer {
extern "C" EMSCRIPTEN_KEEPALIVE void viewerPoll(Worker *worker)
{
    if (worker->notify)
        worker->notify();
}
// clang-format off
EM_JS(void, startWorker, (Worker *owner,unsigned capabilities), {
    const bridge = Module.viewer = {state:0, queue:[], owner};
    bridge.schedule = () => {
        if (bridge.scheduled) return;
        bridge.scheduled = true;
        queueMicrotask(() => {
            bridge.scheduled = false;
            if (bridge.owner) Module._viewerPoll(bridge.owner);
        });
    };
    try {
        const worker = bridge.worker = new Worker("analysis-worker.js");
        worker.onerror = () => { bridge.state = -1; bridge.schedule(); };
        worker.onmessage = ({ data }) =>
        {
            if (data.id !== undefined && bridge.id !== data.id) return;
            bridge.schedule();
            if (data.type === "sessionError" && data.version === 2 && data.id) {
                bridge.file = null;
                bridge.id = "";
                bridge.queue = [{kind: data.reason === "size" ? -2 : -1}];
                return;
            }
            if (data.version !== 2 || data.type === "error") {
                bridge.state = -1;
                return;
            }
            if(data.type==="batch" && bridge.id===data.id){
                if(data.kind>=6 && (data.pngVersion!==3 || data.request!==bridge.pngRequest)) return;
                // Up to four ByteRows pages and one credit-controlled PNG packet.
                if(bridge.queue.length>=5 || !(data.bytes instanceof Uint8Array) || data.bytes.length>65536){
                    bridge.state=-1;
                    return;
                }
                bridge.queue.push(data);
            }
            if (data.type === "ready")
                bridge.state = data.codecs === capabilities ? 1 : -1;
        };
    } catch (e) {
        bridge.state = -1;
        bridge.schedule();
    }
});
Worker::Worker()
{
    startWorker(this,unsigned(formats().size()));
}
Worker::~Worker()
{
    EM_ASM({ Module.viewer.owner = 0; Module.viewer.worker?.terminate(); });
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
    const file=picker.files[0];
    picker.remove();
    if(!file)return;
    bridge.nextFile=file;
    bridge.pending=true;
    bridge.schedule();
 };
 picker.click();
});
void Worker::pick(){chooseLocal();}
bool Worker::picked(){
 return EM_ASM_INT({
    const viewer=Module.viewer;
    if(!viewer.pending)return 0;
    viewer.pending=false;
    viewer.file=viewer.nextFile;
    viewer.nextFile=null;
    return 1;
 });
}

EM_JS(void, submit,(const char *id,int mode,double detail,unsigned unit,unsigned dictionary,unsigned lc,unsigned lp,unsigned pb,unsigned low,unsigned high),{
    const bridge=Module.viewer;
    bridge.id=UTF8ToString(id);
    bridge.queue=[];
    bridge.worker.postMessage({type:"open",version:2,id:bridge.id,file:bridge.file,format:mode,detail,options:[unit,dictionary,lc,lp,pb,low,high]});
});
void Worker::open(Job job){
    m_generation=job.generation;m_pending.reset();
    auto &l=job.limits;
    submit(std::to_string(job.generation).c_str(),int(job.format),double(l.detailFrom),l.unit,l.dictionary,l.lc,l.lp,l.pb,unsigned(l.rawSize),unsigned(l.rawSize>>32));
}
void Worker::cancel(){
    m_pending.reset();
    EM_ASM({
        const bridge=Module.viewer;
        bridge.file=null;
        bridge.nextFile=null;
        bridge.pending=false;
        bridge.queue=[];
        bridge.worker?.postMessage({type:"cancel",id:bridge.id,version:2});
        bridge.id="";
    });
}
EM_JS(int,receive,(Byte* target,unsigned *size,double *offset),{
    const bridge=Module.viewer;
    const data=bridge.queue.shift();
    if(!data)return 0;
    if(bridge.queue.length)bridge.schedule();
    if(data.kind < 0)return data.kind;
    HEAPU8.set(data.bytes,target);
    HEAPU32[size>>2]=data.bytes.length;
    HEAPF64[offset>>3]=data.offset;
    if(data.kind===6)
        bridge.worker.postMessage({type:"pngCredit",id:bridge.id,version:2,pngVersion:3,request:data.request});
    if(data.kind>0 && data.kind<4)
        bridge.worker.postMessage({type:"credit",id:bridge.id,version:2});
    return data.kind;
});
EM_JS(void,request,(double offset),{
 const bridge=Module.viewer;
 bridge.worker.postMessage({type:"page",id:bridge.id,version:2,offset});
});
// clang-format on
void Worker::png(PngQuery q)
{
    if (q.run != m_generation)
        return;
    protocol::Writer writer;
    protocol::query(writer, q);
    m_png.clear();
    auto requestId = std::to_string(q.request);
    // clang-format off
    EM_ASM({
        const bridge=Module.viewer;
        bridge.pngRequest=UTF8ToString($0);
        bridge.queue=bridge.queue.filter(item=>item.kind<6);
        const bytes=HEAPU8.slice($1,$1+$2);
        bridge.worker.postMessage({type:"png",version:2,pngVersion:3,id:bridge.id,request:bridge.pngRequest,bytes},[bytes.buffer]);
    },requestId.c_str(),writer.bytes.data(),writer.bytes.size());
    // clang-format on
}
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
    if (kind < 0) {
        m_pending.reset();
        auto error = std::make_shared<Analysis>();
        error->generation = m_generation;
        if (kind == -2)
            error->fail(Status::Limit, "Unsupported file size");
        else
            error->fail(Status::Io, "Local file read failed");
        return Reply{ Snapshot(error) };
    }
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
    case protocol::Type::PngPart:
    case protocol::Type::PngEnd: {
        if (m_png.size() + size > 3u << 20)
            return failure();
        m_png.insert(m_png.end(), bytes.begin(), bytes.end());
        if (kind == int(protocol::Type::PngPart) + 1)
            break;
        protocol::Reader packet{ m_png };
        PngReply result;
        protocol::pngReply(packet, result);
        auto &tile = result.tile;
        auto invalidPacket = [](const QoiPacket &p) {
            return p.op > QoiOp::RGBA || p.file.end <= p.file.begin || p.file.length() > 5
                    || p.pixels.end <= p.pixels.begin || p.pixels.length() > 62
                    || (p.op == QoiOp::Index && p.bytes[0] >= 64);
        };
        if (!packet.done()
            || (result.qoi
                && (invalidPacket(result.qoi->packet) || result.qoi->write >= 64
                    || std::ranges::any_of(result.qoi->neighbors, invalidPacket)))
            || (result.blockOnly()
                && std::ranges::find(result.blocks, result.token.block, &Block::number)
                        == result.blocks.end())
            || tile.width > 2048 || tile.height > 2048 || tile.width * tile.height > 512 * 512
            || !tile.step || tile.data.size() != tile.width * tile.height * tile.stride
            || result.filter > 4 || result.adaptive > 4 || result.pixel.channel >= 4
            || result.pixel.byte > 1
            || std::ranges::any_of(result.pixelBytes, [](const PixelByte &b) {
                   return b.prediction > 255 || b.residual > 255 || b.result > 255
                           || (b.producer.number && !b.producer.output.contains(b.at));
               }))
            return failure();
        return Reply{ std::move(result) };
    }
    case protocol::Type::Page:
        if (!(offset >= 0 && offset <= 9007199254740991.0))
            return failure();
        return Reply{ PageReply{ m_generation, Offset(offset),
                                 Bytes(bytes.begin(), bytes.end()) } };
    case protocol::Type::Header:
        m_pending = std::make_shared<Analysis>();
        protocol::header(reader, *m_pending);
        if (m_pending->qoi
            && (m_pending->format != Format::Qoi || !m_pending->width || !m_pending->height
                || m_pending->qoi->channels < 3 || m_pending->qoi->channels > 4
                || m_pending->qoi->colorspace > 1 || !m_pending->qoi->packets
                || m_pending->size < 23))
            return failure();
        if (!reader.done() || m_pending->thumbWidth > 112 || m_pending->thumbHeight > 112
            || m_pending->thumbnail.size() != 4 * m_pending->thumbWidth * m_pending->thumbHeight
            || !bitCount(m_pending->size) || m_pending->verified > m_pending->delivered)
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
