#include "worker.h"
#include <utility>
#include <algorithm>
namespace dacoviewer {
Worker::Worker() : m_thread([this](std::stop_token stop) { run(stop); }) { }
Worker::~Worker()
{
    m_thread.request_stop();
    cancel();
}
void Worker::cancel()
{
    std::lock_guard lock(m_mutex);
    stopLocked();
    m_release = true;
    m_wake.notify_all();
}
void Worker::stopLocked()
{
    m_stop.request_stop();
    m_job.reset();
    m_requests.clear();
    m_results.clear();
    m_pending.clear();
}
void Worker::open(Job job)
{
    std::lock_guard lock(m_mutex);
    stopLocked();
    m_stop = std::stop_source();
    m_generation = job.generation;
    m_job = std::move(job);
    m_wake.notify_all();
}
bool Worker::page(Offset generation, Offset offset)
{
    std::lock_guard lock(m_mutex);
    if (m_stop.stop_requested() || m_requests.size() >= 4)
        return false;
    m_requests.emplace_back(generation, offset);
    m_wake.notify_all();
    return true;
}
std::optional<Reply> Worker::poll()
{
    std::lock_guard lock(m_mutex);
    while (!m_results.empty()) {
        auto message = std::move(m_results.front());
        m_results.pop_front();
        m_wake.notify_all();
        if (auto *reply = std::get_if<Reply>(&message)) {
            if (std::holds_alternative<Snapshot>(*reply))
                m_pending.clear();
            return std::move(*reply);
        }
        auto &batch = std::get<Records>(message);
        if (batch.generation != m_generation)
            continue;
        for (auto &node : batch.values)
            m_pending.push_back(std::move(node));
        if (batch.completion) {
            batch.completion->nodes.swap(m_pending);
            return Reply{ Snapshot(std::move(batch.completion)) };
        }
    }
    return { };
}
void Worker::transfer(Analysis analysis, std::stop_token stop)
{
    while (!stop.stop_requested()) {
        Records batch{ analysis.generation, { }, { } };
        batch.values.reserve(std::min<size_t>(analysis.nodes.size(), 256));
        while (!analysis.nodes.empty() && batch.values.size() < 256) {
            batch.values.push_back(std::move(analysis.nodes.front()));
            analysis.nodes.pop_front();
        }
        if (analysis.nodes.empty()) {
            batch.completion = std::make_unique<Analysis>(std::move(analysis));
            publish(std::move(batch), stop);
            return;
        }
        if (!publish(std::move(batch), stop))
            return;
    }
}
bool Worker::publish(Message reply, std::stop_token stop)
{
    std::unique_lock lock(m_mutex);
    m_wake.wait(lock, stop, [this] { return m_results.size() < 4; });
    if (stop.stop_requested())
        return false;
    m_results.push_back(std::move(reply));
    return true;
}
void Worker::run(std::stop_token shutdown)
{
    std::unique_ptr<Source> source;
    Offset generation = 0;
    while (!shutdown.stop_requested()) {
        std::unique_lock lock(m_mutex);
        m_wake.wait(lock, shutdown, [this] { return m_release || m_job || !m_requests.empty(); });
        if (shutdown.stop_requested())
            return;
        if (std::exchange(m_release, false)) {
            lock.unlock();
            source.reset();
            generation = 0;
            continue;
        }
        auto stop = m_stop.get_token();
        auto job = std::exchange(m_job, { });
        std::pair<Offset, Offset> request{ };
        if (!job) {
            request = m_requests.front();
            m_requests.pop_front();
        }
        lock.unlock();
        try {
            if (job) {
                if (job->replayGeneration
                    && (generation != job->replayGeneration || !source || !source->valid())) {
                    generation = job->generation;
                    throw std::runtime_error("Replay source changed");
                }
                generation = job->generation;
                if (!job->candidate.empty())
                    source = std::make_unique<Memory>(std::move(job->candidate));
                else if (!job->replayGeneration)
                    source = openFile(job->path);
                if (!source) {
                    auto error = std::make_shared<Analysis>();
                    error->generation = generation;
                    error->fail(Status::Io, "Cannot open file");
                    publish(Reply{ Snapshot(error) }, stop);
                    continue;
                }
            }
            if (!source || (!job && request.first != generation))
                continue;
            auto at = request.second;
            if (job && job->compare) {
                Comparison report{ generation, { } };
                if (source->size() > 1u << 20)
                    throw std::runtime_error("Comparison input exceeds 1 MiB");
                Bytes original(size_t(source->size()));
                if (source->read(0, original).status != ReadStatus::Ready)
                    throw std::runtime_error("Comparison read failed");
                Memory input(std::move(original));
                for (auto block : { 4096u, 32768u })
                    for (auto format : { Format::Drl, Format::Zlib }) {
                        if (stop.stop_requested())
                            break;
                        report.candidates.push_back(encode(input, format, block, stop));
                    }
                if (!source->valid())
                    throw std::runtime_error("Comparison source changed");
                publish(std::move(report), stop);
                continue;
            }
            if (at > source->size())
                continue;
            Bytes data(size_t(std::min<Offset>(source->size() - at, 65536)));
            if (source->read(at, data).status != ReadStatus::Ready)
                throw std::runtime_error("File changed or read failed");
            if (!publish(PageReply{ generation, at, std::move(data) }, stop))
                continue;
            if (job) {
                auto analysis = analyze(*source, job->format, job->limits, stop, generation);
                transfer(std::move(analysis), stop);
            }
        } catch (const std::exception &error) {
            auto result = std::make_shared<Analysis>();
            result->generation = generation;
            result->fail(Status::Io, error.what());
            publish(Reply{ Snapshot(result) }, stop);
            source.reset();
        }
    }
}
} // namespace dacoviewer
