#include "worker.h"
#include <iostream>
#include <chrono>
#include <algorithm>
#include <array>
#ifdef __linux__
#  include <sys/resource.h>
#endif
using namespace dacoviewer;
using Clock = std::chrono::steady_clock;
double elapsed(Clock::time_point start)
{
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}
Reply wait(Worker &worker)
{
    for (;;) {
        if (auto reply = worker.poll())
            return std::move(*reply);
        std::this_thread::sleep_for(std::chrono::microseconds(100));
    }
}
int main(int argc, char **argv)
{
    if (argc != 2)
        return 1;
    Limits limits;
    limits.input = 512ULL << 20;
    Job job{ 1, argv[1], Format::Raw, limits };
    std::array<std::array<double, 5>, 4> timings{ };
    size_t records = 0, queued = 0;
    for (unsigned i = 0; i < 5; ++i) {
        auto start = Clock::now();
        Worker worker;
        worker.open(job);
        auto first = std::get<PageReply>(wait(worker));
        queued = first.data.size();
        timings[0][i] = elapsed(start);
        auto analysis = std::get<Snapshot>(wait(worker));
        if (analysis->stats.wire.count != analysis->size || !analysis->size)
            return 2;
        timings[1][i] = double(analysis->size) / (1 << 20) * 1000.0 / elapsed(start);
        records = analysis->nodes.size();
        start = Clock::now();
        worker.page(1, analysis->size - 1);
        if (std::get<PageReply>(wait(worker)).data.empty())
            return 3;
        timings[2][i] = elapsed(start);
        start = Clock::now();
        {
            Worker cancel;
            cancel.open(job);
            (void)wait(cancel);
            start = Clock::now();
            cancel.cancel();
        }
        timings[3][i] = elapsed(start);
    }
    for (auto &metric : timings) {
        std::ranges::sort(metric);
        std::cout << metric[2] << ' ';
    }
    std::cout << records << ' ' << queued;
#ifdef __linux__
    rusage usage{ };
    getrusage(RUSAGE_SELF, &usage);
    std::cout << ' ' << usage.ru_maxrss;
#endif
    std::cout << '\n';
}
