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
// clang-format on
void Worker::open(Job) { }
void Worker::cancel() { }
bool Worker::page(Offset, Offset)
{
    return false;
}
std::optional<Reply> Worker::poll()
{
    return { };
}
} // namespace dacoviewer
