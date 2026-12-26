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
    bool page(Offset generation, Offset offset);
    std::optional<Reply> poll();

private:
    void run(std::stop_token shutdown);
    void stopLocked();
    bool m_release = false;
    bool publish(Reply reply, std::stop_token stop);
    std::mutex m_mutex;
    std::condition_variable_any m_wake;
    std::stop_source m_stop;
    std::optional<Job> m_job;
    std::deque<std::pair<Offset, Offset>> m_requests;
    std::deque<Reply> m_results;
    std::jthread m_thread;
};
} // namespace dacoviewer
#endif
