#ifndef DACOVIEWER_INSPECT_H
#define DACOVIEWER_INSPECT_H
#include "driver.h"
#include <dacoexec/archive.hpp>
#include <memory>

namespace dacoviewer {
using Wire = std::span<const Byte>;
// dacoexec's absolute reader and the field walker share a small page cache.
// The file extent may exceed size_t. Only page-local indices are narrowed.
class RangeInput
{
public:
    RangeInput(Source &source, Offset budget, StopToken stop)
        : m_source(source), m_extent(source.size()), m_remaining(budget), m_stop(stop)
    {
    }
    dacoexec::read_result operator()(Offset offset, std::span<Byte> target) noexcept;
    Status status() const { return m_status; }
    Source &source() const { return m_source; }

private:
    static constexpr size_t pageSize = 16384;
    struct Page
    {
        Offset start = 0;
        size_t length = 0;
        std::array<Byte, pageSize> bytes;
    };
    bool fill(Page &page, Offset offset) noexcept;
    Source &m_source;
    Offset m_extent;
    Offset m_remaining;
    StopToken m_stop;
    Status m_status = Status::Complete;
    std::array<Page, 8> m_pages;
    size_t m_next = 0;
};
struct Inspection
{
    Analysis &a;
    const Limits &limits;
    StopToken stop;
    Bytes bytes{ };
    std::unique_ptr<RangeInput> ranges{ };
    bool load(Source &source);
    bool active();
    Offset field(std::string label, Offset begin, Offset size, Offset value = 0, Offset parent = 0,
                 Kind kind = Kind::Field, std::string text = { });
    void publish(Wire data);
    template <class T>
    bool check(const T &result)
    {
        if (ranges && !active())
            return false;
        if (auto error = result.error_if()) {
            codecError(a, *error);
            return false;
        }
        return true;
    }
    template <class Decoder>
    void selected(Decoder &decoder)
    {
        Bytes page(65536);
        while (active()) {
            auto step = decoder.step(*ranges, page, limits.quota);
            auto progress = decoder.progress();
            recordProgress(a, progress);
            if (a.consumed > limits.input)
                return a.fail(Status::Limit, "Selection input budget reached");
            if (progress.written_ > page.size() || progress.written_ > limits.output - a.delivered)
                return a.fail(Status::Limit, "Selection output budget reached");
            publish(Wire(page).first(progress.written_));
            a.verified = std::min(a.delivered, progress.verified_bytes_);
            if (!check(step))
                return;
            if (*step.value_if() == dacoexec::step_status::done) {
                a.status = Status::Complete;
                return;
            }
        }
    }
    Offset number(Offset at, size_t count, bool big = false) const;
    void nested(Format format, const std::vector<Range> &segments, Offset parent, bool sameOutput);
};
std::string escaped(Wire bytes);
std::string entryName(const dacoexec::archive::entry &entry);
} // namespace dacoviewer
#endif
