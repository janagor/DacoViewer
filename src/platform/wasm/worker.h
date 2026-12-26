#ifndef DACOVIEWER_WASM_WORKER_H
#define DACOVIEWER_WASM_WORKER_H
#include "../session.h"
namespace dacoviewer {
class Worker
{
public:
    Worker();
    ~Worker();
    bool ready() const;
    void pick();
    bool picked();
    bool failed() const;
    void open(Job);
    void cancel();
    bool page(Offset, Offset);
    std::optional<Reply> poll();
    size_t pendingRecords() const { return m_pending ? m_pending->nodes.size() : 0; }

private:
    std::shared_ptr<Analysis> m_pending;
    Offset m_generation = 0;
    Bytes m_buffer = Bytes(65536);
};
} // namespace dacoviewer
#endif
