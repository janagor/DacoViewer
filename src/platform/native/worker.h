#ifndef DACOVIEWER_WORKER_H
#define DACOVIEWER_WORKER_H
#include "file.h"
#include "encode.h"
#include <dacoviewer/analysis.h>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <variant>

namespace dacoviewer {
/*! One coalescing open slot. Only the worker touches the source. */
class Worker
{
public:
    Worker();
    ~Worker();
    void open(Job job);
    void cancel();
    void png(PngQuery query);
    bool page(Offset generation, Offset offset);
    std::optional<Reply> poll();
    size_t pendingRecords()
    {
        std::lock_guard lock(m_mutex);
        return m_pending.size();
    }

private:
    void run(std::stop_token shutdown);
    void stopLocked();
    bool m_release = false;
    struct Records
    {
        Offset generation;
        std::vector<Node> values;
        std::unique_ptr<Analysis> completion;
    };
    using Message = std::variant<Reply, Records>;
    bool publish(Message message, std::stop_token stop);
    void transfer(Analysis analysis, std::stop_token stop);
    std::mutex m_mutex;
    std::condition_variable_any m_wake;
    std::stop_source m_stop, m_pngStop;
    std::optional<PngQuery> m_png;
    std::optional<Job> m_job;
    std::deque<std::pair<Offset, Offset>> m_requests;
    std::deque<Message> m_results;
    std::deque<Node> m_pending;
    Offset m_generation = 0;
    std::jthread m_thread;
};
} // namespace dacoviewer
#endif
