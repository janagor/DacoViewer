#include "inspect.h"
#include "pngdata.h"
namespace dacoviewer {
bool RangeInput::fill(Page &page, Offset offset) noexcept
{
    if (!m_remaining) {
        m_status = Status::Limit;
        return false;
    }
    page.start = m_remaining < pageSize ? offset : offset - offset % pageSize;
    page.length = size_t(std::min<Offset>({ pageSize, m_remaining, m_extent - page.start }));
    m_remaining -= page.length;
    // The public decoder callback is noexcept. A native file cache can
    // still throw while allocating or refreshing a page.
#ifdef __cpp_exceptions
    try {
#endif
        m_status =
                readExact(m_source, page.start, std::span(page.bytes).first(page.length), m_stop);
#ifdef __cpp_exceptions
    } catch (const std::bad_alloc &) {
        m_status = Status::Limit;
    } catch (...) {
        m_status = Status::Io;
    }
#endif
    return m_status == Status::Complete;
}
dacoexec::read_result RangeInput::operator()(Offset offset, std::span<Byte> target) noexcept
{
    if (m_status != Status::Complete || offset > m_extent)
        return { .failed_ = true };
    size_t written = 0;
    while (written < target.size() && offset < m_extent) {
        auto page = std::ranges::find_if(m_pages, [offset](const auto &p) {
            return offset >= p.start && offset - p.start < p.length;
        });
        if (page == m_pages.end()) {
            page = m_pages.begin() + (m_next++ % m_pages.size());
            if (!fill(*page, offset))
                return { .failed_ = true };
        }
        auto local = size_t(offset - page->start);
        auto n = std::min(target.size() - written, page->length - local);
        std::ranges::copy(std::span(page->bytes).subspan(local, n),
                          target.subspan(written).begin());
        written += n;
        offset += n;
    }
    return { .count_ = written, .final_ = offset == m_extent };
}
bool Inspection::load(Source &source)
{
    if (a.format == Format::Zip || a.format == Format::Tiff || a.format == Format::SevenZip) {
        ranges = std::make_unique<RangeInput>(source, limits.input, stop);
        return true;
    }
    if (source.size() > std::min<Offset>(limits.input, 32u << 20)) {
        a.fail(Status::Limit, "Input exceeds bounded inspection window");
        return false;
    }
    bytes.resize(size_t(source.size()));
    auto status = readExact(source, 0, bytes, stop);
    if (status != Status::Complete) {
        a.fail(status, "Incomplete inspection input");
        return false;
    }
    return true;
}
bool Inspection::active()
{
    if (ranges && ranges->status() != Status::Complete) {
        auto status = ranges->status();
        a.fail(status,
               status == Status::Limit ? "Range read budget reached" : "Range read interrupted");
        return false;
    }
    if (!stop.stop_requested())
        return true;
    a.fail(Status::Cancelled, "Cancelled");
    return false;
}
Offset Inspection::field(std::string label, Offset begin, Offset size, Offset value, Offset parent,
                         Kind kind, std::string text)
{
    if (begin > a.size || size > a.size - begin || (ranges && ranges->status() != Status::Complete))
        return 0;
    Node node{ 0, parent, kind, std::move(label), { begin * 8, (begin + size) * 8 }, value };
    node.text = std::move(text);
    return a.add(std::move(node), limits);
}
void Inspection::publish(Wire data)
{
    a.stats.plain.add(data);
    auto retained = data.first(std::min(limits.preview - a.preview.size(), data.size()));
    a.preview.insert(a.preview.end(), retained.begin(), retained.end());
    a.delivered += data.size();
}
Offset Inspection::number(Offset at, size_t count, bool big) const
{
    auto extent = ranges ? a.size : bytes.size();
    if (count > 8 || at > extent || count > extent - at)
        return 0;
    std::array<Byte, 8> fieldBytes;
    Wire data;
    if (ranges) {
        if ((*ranges)(at, std::span(fieldBytes).first(count)).count_ != count)
            return 0;
        data = fieldBytes;
    } else {
        data = Wire(bytes).subspan(size_t(at), count);
    }
    Offset value = 0;
    for (size_t i = 0; i < count; ++i)
        value = value * 256 + std::to_integer<unsigned>(data[big ? i : count - i - 1]);
    return value;
}
std::string entryName(const dacoexec::archive::entry &entry)
{
    return std::to_string(entry.index_ + 1) + "  " + escaped(entry.name_);
}
std::string escaped(Wire bytes)
{
    std::string name;
    constexpr char hex[] = "0123456789ABCDEF";
    for (auto byte : bytes) {
        if (name.size() > 112) {
            name += "...";
            break;
        }
        auto c = std::to_integer<unsigned>(byte);
        if (c >= 32 && c < 127 && c != '<' && c != '>' && c != '\\' && c != '&')
            name += char(c);
        else {
            name += "\\x";
            name += hex[c / 16];
            name += hex[c % 16];
        }
    }
    return name;
}
void Inspection::nested(Format format, const std::vector<Range> &segments, Offset parent,
                        bool sameOutput)
{
    if (segments.empty())
        return;
    Limits budget = limits;
    budget.records = a.remainingRecords(limits) / 2;
    if (((!parent || !budget.records) && !a.pngData) || limits.output <= a.delivered) {
        a.description += " · Child trace unavailable within budget";
        return;
    }
    budget.preview = 0;
    budget.output -= a.delivered;
    std::vector<Offset> zipStarts;
    auto &starts = a.pngData ? a.pngData->starts : zipStarts;
    Analysis decoded;
    if (ranges) {
        // ZIP has one contiguous payload. Keep its absolute position in
        // the slice and expose only payload-relative reads to DEFLATE.
        auto payload = segments.front();
        if (segments.size() != 1 || !payload.length() || payload.length() > limits.input)
            return;
        auto child = Slice::make(ranges->source(), payload.begin, payload.length());
        if (!child)
            return;
        starts.push_back(0);
        decoded = analyze(*child, format, budget, stop);
    } else {
        auto &png = *a.pngData;
        if (png.header.filtered_bytes_ > budget.output) {
            a.description += " · Child trace unavailable within budget";
            return;
        }
        for (auto part : segments) {
            starts.push_back(png.summary.zlib * 8);
            png.summary.zlib += part.length();
        }
        budget.preview = size_t(png.header.filtered_bytes_);
        if (limits.observe) {
            png.trace.remaining = std::min<size_t>(8 << 20, a.remainingMetadata(limits) / 4);
            a.extraMetadata += png.trace.remaining;
            budget.records = a.remainingRecords(limits) / 2;
            budget.pngTrace = &png.trace;
        }
        // The temporary child tree can coexist with the physical records.
        budget.metadata = a.remainingMetadata(limits) / 2;
        IdatSource child(png);
        decoded = analyze(child, format, budget, stop);
        if (decoded.status == Status::Complete && active()) {
            png.rows = std::move(decoded.preview);
            png.raster = std::move(a.preview);

            if (!png.reconstruct(stop)) {
                if (active())
                    a.fail(Status::Internal, "PNG scanline reconstruction mismatch");
                return;
            }
            a.png = std::make_shared<PngSummary>(png.summary);
        }
    }
    if (!active())
        return;
    if (decoded.status == Status::Limit) {
        a.description += " · Child trace unavailable within budget";
        return;
    }
    if (decoded.status != Status::Complete) {
        // Keep the validated parent index and output. A failed child read
        // must still suspend or fail the inspection so the caller can retry.
        a.childReadFailed = decoded.status == Status::Io;
        a.fail(decoded.status, "Child trace · " + decoded.diagnostic);
        return;
    }
    a.omit(decoded.firstOmitted, decoded.omitted);
    // Each fragment is a separate wire record. A split code has no
    // individual exact output link. PNG zlib output is filtered bytes.
    for (const auto &event : decoded.nodes) {
        if (!event.bits.length() || event.kind == Kind::End || event.kind == Kind::Scope)
            continue;
        auto at = event.bits.begin;
        auto i = size_t(std::upper_bound(starts.begin(), starts.end(), at) - starts.begin() - 1);
        while (at < event.bits.end && i < segments.size()) {
            if (!active())
                return;
            auto next = std::min(event.bits.end, starts[i] + 8 * segments[i].length());
            auto wire = segments[i].begin * 8 + at - starts[i];
            bool whole = at == event.bits.begin && next == event.bits.end;
            Node n{ 0,
                    a.pngData ? a.pngData->parents[i] : parent,
                    event.kind,
                    whole ? event.label : event.label + " (fragment)",
                    { wire, wire + next - at },
                    event.value };
            n.order = event.order;
            n.sequence = event.sequence;
            n.block = event.block;
            n.member = event.member;
            if (whole && sameOutput) {
                n.mapping = event.mapping;
                n.output = event.output;
                n.dependency = event.dependency;
                // The only child sharing parent plaintext is ZIP's one contiguous payload.
                auto relocate = [&](Range bits) {
                    auto delta = segments.front().begin * 8;
                    return bits.length() ? Range{ bits.begin + delta, bits.end + delta } : Range{ };
                };
                n.codeBits = relocate(event.codeBits);
                n.distanceBits = relocate(event.distanceBits);
                n.verified = n.output.length() && n.output.end <= a.verified;
            }
            if (whole) {
                n.widths = event.widths;
                n.text = event.text;
            }
            if (!a.add(std::move(n), limits))
                return;
            at = next;
            ++i;
        }
    }
}
} // namespace dacoviewer
