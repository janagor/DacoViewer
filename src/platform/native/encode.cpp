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
#ifdef DACOVIEWER_CODEC
#  include "../../codecs/pngdata.h"
#  include <dacoexec/png.hpp>
#  include "../../codecs/qoidata.h"
#  include <dacoexec/qoi.hpp>
namespace dacoviewer {
Analysis encodeQoi(const QoiData &data, const Limits &limits, StopToken stop, Offset generation,
                   Bytes &file)
{
    using namespace dacoexec;
    file.clear();
    auto failure = [&](Status status, const char *why) {
        file.clear();
        Analysis result;
        result.format = Format::Qoi;
        result.generation = generation;
        result.fail(status, why);
        return result;
    };
    qoi::encode_options options;
    options.colorspace_ = qoi::colorspace(data.summary.colorspace);
    options.limits_.max_input_bytes_ = limits.output;
    options.limits_.max_output_bytes_ = std::min<Offset>(limits.input, 32u << 20);
    auto sink = [&](std::span<const Byte> bytes) {
        if (bytes.size() > options.limits_.max_output_bytes_ - file.size())
            return write_result{ 0, true };
        file.insert(file.end(), bytes.begin(), bytes.end());
        return write_result{ bytes.size(), false };
    };
    auto order = data.summary.channels == 3 ? image::order::rgb : image::order::rgba;
    image::view view{ { data.width, data.height, order }, data.raster, { } };
    auto start = std::chrono::steady_clock::now();
    auto run = qoi::encode(view, sink, options, stop);
    auto elapsed = std::chrono::steady_clock::now() - start;
    if (stop.stop_requested())
        return failure(Status::Cancelled, "Cancelled");
    if (!run.has_value() || run.value_if()->status_ != encode_status::complete)
        return failure(Status::Limit, "QOI encoder failed or exceeded its budget");
    Memory check(std::move(file));
    auto candidate = analyze(check, Format::Qoi, limits, stop, generation);
    if (stop.stop_requested())
        return failure(Status::Cancelled, "Cancelled");
    if (candidate.status != Status::Complete || !candidate.qoiData || candidate.width != data.width
        || candidate.height != data.height || candidate.qoi->channels != data.summary.channels
        || candidate.qoi->colorspace != data.summary.colorspace
        || candidate.qoiData->raster != data.raster)
        return failure(Status::Internal, "QOI round trip failed · candidate discarded");
    candidate.encodingMs = std::chrono::duration<double, std::milli>(elapsed).count();
    file = candidate.qoiData->wire;
    return candidate;
}
Analysis encodePng(const PngData &d, unsigned filter, const Limits &limits, StopToken stop,
                   Offset generation, Bytes &file, double &milliseconds)
{
    using namespace dacoexec;
    Analysis result;
    result.format = Format::Png;
    result.generation = generation;
    file.clear();
    auto fail = [&](Status status, const char *why) {
        file.clear();
        result.fail(status, why);
        return std::move(result);
    };
    if (filter > 4)
        return fail(Status::Invalid, "Unknown fixed PNG filter");
    png::encode_options options;
    options.filter_ = png::filter(filter);
    options.interlaced_ = d.header.interlaced_;
    options.transparency_ = d.key;
    options.limits_.max_workspace_bytes_ = 32u << 20;
    auto cap = std::min<Offset>(limits.input, 32u << 20);
    options.limits_.max_output_bytes_ = cap;
    auto sink = [&](std::span<const Byte> bytes) {
        if (bytes.size() > cap - file.size())
            return write_result{ 0, true };
        file.insert(file.end(), bytes.begin(), bytes.end());
        return write_result{ bytes.size(), false };
    };
    image::view view{ d.header.layout_, d.raster, { } };
    if (d.summary.indexed)
        view.palette_ = d.palette;
    auto start = std::chrono::steady_clock::now();
    auto run = png::encode(view, sink, options, stop);
    milliseconds =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start)
                    .count();
    if (stop.stop_requested())
        return fail(Status::Cancelled, "Cancelled");
    if (!run.has_value() || run.value_if()->status_ != encode_status::complete)
        return fail(Status::Limit, "PNG encoder failed or exceeded its budget");
    // The writer accepts palettes only for indexed input. A truecolor
    // suggested palette is already a validated complete chunk in the source.
    if (!d.summary.indexed && !d.palette.empty()) {
        auto count = 12 + 3 * d.palette.size();
        if (count > cap - file.size())
            return fail(Status::Limit, "PNG palette exceeds output cap");
        auto first = d.wire.data() + d.plte - 8;
        file.insert(file.begin() + 33, first, first + count);
    }
    Memory check(std::move(file));
    auto candidate = analyze(check, Format::Png, limits, stop, generation);
    if (stop.stop_requested())
        return fail(Status::Cancelled, "Cancelled");
    auto &data = candidate.pngData;
    if (candidate.status != Status::Complete || !data || data->header.layout_ != view.layout_
        || data->header.interlaced_ != options.interlaced_ || data->key != d.key
        || data->palette != d.palette || data->raster != d.raster
        || data->summary.filters[filter] != data->summary.rows)
        return fail(Status::Internal, "PNG round trip failed · candidate discarded");
    candidate.encodingMs = milliseconds;
    file = data->wire;
    return candidate;
}
} // namespace dacoviewer
#endif
