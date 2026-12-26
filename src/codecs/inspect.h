#ifndef DACOVIEWER_INSPECT_H
#define DACOVIEWER_INSPECT_H
#include "driver.h"
#include <dacoexec/archive.hpp>
#include <memory>

namespace dacoviewer {
// A bounded snapshot gives seekable decoders a stable range source across
// yields. It also lets structure readers inspect the same immutable bytes.
using Wire = std::span<const Byte>;
struct Inspection
{
    Analysis &a;
    const Limits &limits;
    StopToken stop;
    Bytes bytes{ };
    bool load(Source &source);
    bool active();
    Offset field(std::string label, Offset begin, Offset size, Offset value = 0, Offset parent = 0,
                 Kind kind = Kind::Field, std::string text = { });
    void publish(Wire data);
    template <class T>
    bool check(const T &result)
    {
        if (auto error = result.error_if()) {
            codecError(a, *error);
            return false;
        }
        return true;
    }
    template <class Decoder>
    void selected(Decoder &decoder)
    {
        dacoexec::archive::memory_source input{ bytes };
        Bytes page(65536);
        while (active()) {
            auto step = decoder.step(input, page, limits.quota);
            auto progress = decoder.progress();
            recordProgress(a, progress);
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
    Offset number(size_t at, size_t count, bool big = false) const;
    void nested(Format format, const std::vector<Range> &segments, Offset parent, bool sameOutput);
};
std::string escaped(Wire bytes);
std::string entryName(const dacoexec::archive::entry &entry);
} // namespace dacoviewer
#endif
