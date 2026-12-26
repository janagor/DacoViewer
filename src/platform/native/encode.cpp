#include "encode.h"
#include <algorithm>
#include <chrono>
#ifdef DACOVIEWER_CODEC
#  include <dacoexec/rle.hpp>
#  include <dacoexec/zlib.hpp>
#endif

namespace dacoviewer {
Candidate encode(Source &source, Format format, size_t block, std::stop_token stop, size_t cap)
{
    Candidate result{ format, block };
#ifdef DACOVIEWER_CODEC
    if (format != Format::Drl && format != Format::Zlib)
        return result;
    if (!block || block > (format == Format::Drl ? 16u << 20 : 65535u) || source.size() > (1u << 20)
        || cap > 4u << 20) {
        result.status = Status::Limit;
        return result;
    }
    if (stop.stop_requested()) {
        result.status = Status::Cancelled;
        return result;
    }
    Bytes original(size_t(source.size()));
    if (auto status = readExact(source, 0, original, stop); status != Status::Complete) {
        result.status = status;
        return result;
    }
    auto remaining = std::span<const Byte>(original);
    auto read = [&](std::span<Byte> page) {
        auto count = std::min(page.size(), remaining.size());
        std::ranges::copy(remaining.first(count), page.begin());
        remaining = remaining.subspan(count);
        return dacoexec::read_result{ count, remaining.empty(), false };
    };
    auto write = [&](std::span<const Byte> page) {
        auto count = std::min(cap - result.wire.size(), page.size());
        result.wire.insert(result.wire.end(), page.data(), page.data() + count);
        return dacoexec::write_result{ count, count != page.size() };
    };
    auto start = std::chrono::steady_clock::now();
    auto run = format == Format::Drl
            ? dacoexec::rle::encode(read, write, { block, source.size(), cap }, stop)
            : dacoexec::zlib::encode(read, write, { block, source.size(), cap }, stop);
    result.milliseconds =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start)
                    .count();
    if (auto error = run.error_if()) {
        result.status = error->code_ == dacoexec::errc::output_limit_exceeded ? Status::Limit
                                                                              : Status::Invalid;
    } else if (run.value_if()->status_ != dacoexec::encode_status::complete
               || stop.stop_requested()) {
        result.status = Status::Cancelled;
    } else {
        Memory candidate(result.wire);
        Limits limits;
        limits.frame = std::max<size_t>(1, original.size());
        limits.output = std::max<size_t>(1, original.size());
        auto checked = analyze(candidate, format, limits, stop);
        result.status = checked.status;
        if (checked.status == Status::Complete
            && (checked.preview != original || checked.verified != original.size()
                || !source.valid()))
            result.status = Status::Internal;
        result.framing = checked.stats.framing;
        result.unknown = checked.stats.unknown;
        result.partial = result.unknown || (format == Format::Zlib && checked.omitted);
    }
    if (result.status != Status::Complete)
        result.wire.clear();
#else
    (void)source;
    (void)stop;
    (void)cap;
#endif
    return result;
}
} // namespace dacoviewer
