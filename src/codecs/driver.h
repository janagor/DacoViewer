#ifndef DACOVIEWER_DRIVER_H
#define DACOVIEWER_DRIVER_H
#include <dacoviewer/analysis.h>
#include <dacoexec/decoder.hpp>
#include <dacoexec/error.hpp>
#include <algorithm>
namespace dacoviewer {
// Preserve decoder progress before testing for failure. Delivery and
// integrity depend on which outputs the adapter publishes (e.g. GIF).
inline void recordProgress(Analysis &a, const dacoexec::decode_progress &p)
{
    a.consumed = p.input_bytes_;
    a.logicalBits = p.bit_offset_;
    a.reserved = p.reserved_bytes_;
    a.decoded = p.decoded_bytes_;
    a.validatedFrames = p.frames_;
    a.members = p.members_;
    a.blocks = p.blocks_;
}
inline void codecError(Analysis &a, dacoexec::failure error)
{
    using enum dacoexec::errc;
    Status status = Status::Invalid;
    switch (error.code_) {
    case checksum_mismatch:
        status = Status::Integrity;
        break;
    case truncated_input:
    case truncated_archive:
        status = Status::Truncated;
        break;
    case input_limit_exceeded:
    case output_limit_exceeded:
    case capacity_exceeded:
    case numeric_overflow:
    case codeword_limit_exceeded:
        status = Status::Limit;
        break;
    case invalid_argument:
    case invalid_state:
        status = Status::Internal;
        break;
    case io_error:
        status = Status::Io;
        break;
    case unsupported_coder:
        status = Status::Unsupported;
        break;
    default:
        break;
    }
    a.code = int(error.code_);
    a.field = int(error.field_);
    a.fail(status,
           status == Status::Integrity ? "Integrity check failed"
                                       : dacoexec::make_error_code(error).message() + " (field "
                           + std::to_string(a.field) + ")",
           error.has_offset_ ? std::optional(error.bit_offset_) : std::nullopt);
}
template <class Decoder, class Step>
void drive(Source &source, Analysis &a, const Limits &limits, StopToken stop, Decoder &decoder,
           Step step)
{
    using enum dacoexec::step_status;
    Bytes input(std::clamp<size_t>(limits.page, 1, 65536)), output(input.size());
    std::span<const Byte> pending;
    Offset fetched = 0;
    bool refill = true;
    for (;;) {
        if (stop.stop_requested()) {
            (void)decoder.cancel();
            return a.fail(Status::Cancelled, "Cancelled");
        }
        if (refill && fetched < source.size()) {
            if (fetched >= limits.input)
                return a.fail(Status::Limit, "Input budget reached");
            auto count =
                    std::min<Offset>(input.size(), std::min(limits.input, source.size()) - fetched);
            auto read = source.read(fetched, std::span(input).first(size_t(count)));
            if (read.status == ReadStatus::Pending)
                return a.fail(Status::Pending, "Awaiting input");
            if (!read.count || read.count > count || read.status == ReadStatus::Error)
                return a.fail(Status::Io, "Read failed");
            pending = std::span(input).first(read.count);
            fetched += read.count;
        }
        const bool final = fetched == source.size();
        auto result = step(pending, final, std::span(output), limits.quota);
        auto p = decoder.progress();
        if (p.consumed_ > pending.size() || p.written_ > output.size()
            || p.written_ > limits.output - a.delivered)
            return a.fail(Status::Internal, "Invalid decoder progress");
        pending = pending.subspan(p.consumed_);
        const auto retain = std::min(limits.preview - a.preview.size(), p.written_);
        a.preview.insert(a.preview.end(), output.data(), output.data() + retain);
        recordProgress(a, p);
        a.delivered += p.written_;
        a.stats.plain.add(std::span(output).first(p.written_));
        a.verified = std::min(a.delivered, p.verified_bytes_);
        if (auto error = result.error_if())
            return codecError(a, *error);
        const auto status = *result.value_if();
        if (status == cancelled || stop.stop_requested())
            return a.fail(Status::Cancelled, "Cancelled");
        if (status == done) {
            if (!final || !pending.empty() || !p.complete_ || a.delivered != p.delivered_bytes_)
                return a.fail(Status::Internal, "Incomplete decoder termination");
            a.status = Status::Complete;
            return;
        }
        refill = status == need_input;
        if ((refill && (final || !pending.empty()))
            || (status == need_output && !p.written_ && !p.consumed_))
            return a.fail(Status::Internal, "Decoder stalled");
    }
}
} // namespace dacoviewer
#endif
