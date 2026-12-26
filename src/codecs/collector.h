#ifndef DACOVIEWER_COLLECTOR_H
#define DACOVIEWER_COLLECTOR_H
#include <dacoexec/trace.hpp>
#include <array>
#include <stop_token>
namespace dacoviewer {
namespace trace = dacoexec::trace;
static_assert(trace::revision == 1);
struct Captured
{
    trace::event event{ };
    std::array<unsigned, 286> widths{ };
};
struct Collector
{
    std::array<Captured, 256> entries{ };
    size_t count = 0;
    bool invalid = false;
    uint64_t next = 1;
    trace::control operator()(const trace::event &event) noexcept
    {
        if (event.sequence_ != next++ || count == entries.size()) {
            invalid = true;
            return trace::control::cancel;
        }
        auto &slot = entries[count++];
        slot.event = event;
        if (auto *table = std::get_if<trace::table>(&slot.event.data_)) {
            if (table->widths_.size() > slot.widths.size()) {
                invalid = true;
                return trace::control::cancel;
            }
            std::ranges::copy(table->widths_, slot.widths.begin());
            table->widths_ = std::span(slot.widths).first(table->widths_.size());
        }
        return trace::control::proceed;
    }
};
} // namespace dacoviewer
#endif
