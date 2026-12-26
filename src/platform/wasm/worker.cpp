#include "worker.h"
#include <emscripten.h>
namespace dacoviewer {
// clang-format off
EM_JS(void, startWorker, (), {
    const bridge = Module.viewer = { state : 0 };
    try {
        const worker = bridge.worker = new Worker("analysis-worker.js");
        worker.onerror = () => bridge.state = -1;
        worker.onmessage = ({ data }) =>
        {
            if (data.version !== 1 || data.type === "error") {
                bridge.state = -1;
                return;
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
 picker.onchange=()=>{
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
// clang-format on
bool Worker::page(Offset, Offset)
{
    return false;
}
std::optional<Reply> Worker::poll()
{
    return { };
}
} // namespace dacoviewer
