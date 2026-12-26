#include "inspect.h"
namespace dacoviewer {
bool Inspection::load(Source &source)
{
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
    if (!stop.stop_requested())
        return true;
    a.fail(Status::Cancelled, "Cancelled");
    return false;
}
Offset Inspection::field(std::string label, Offset begin, Offset size, Offset value, Offset parent,
                         Kind kind, std::string text)
{
    if (begin > a.size || size > a.size - begin)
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
    a.decoded = a.delivered;
}
Offset Inspection::number(size_t at, size_t count, bool big) const
{
    if (count > 8 || at > bytes.size() || count > bytes.size() - at)
        return 0;
    Offset value = 0;
    for (size_t i = 0; i < count; ++i)
        value = value * 256 + std::to_integer<unsigned>(bytes[at + (big ? i : count - i - 1)]);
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
    if (!parent || segments.empty() || !a.remainingRecords(limits) || limits.output <= a.delivered)
        return;
    Bytes data;
    size_t size = 0;
    for (auto part : segments) {
        if (!part.length() || part.end > bytes.size() || part.length() > bytes.size() - size)
            return;
        size += size_t(part.length());
    }
    data.reserve(size);
    std::vector<Offset> starts;
    for (auto segment : segments) {
        if (!active() || segment.end > bytes.size()
            || segment.length() > limits.input - data.size())
            return;
        if (!segment.length())
            continue;
        starts.push_back(data.size() * 8);
        auto part = Wire(bytes).subspan(size_t(segment.begin), size_t(segment.length()));
        data.insert(data.end(), part.begin(), part.end());
    }
    if (data.empty() || starts.size() != segments.size())
        return;
    Memory child(std::move(data));
    Limits budget = limits;
    budget.records = a.remainingRecords(limits) / 2;
    budget.preview = 0;
    budget.output -= a.delivered;
    if (!budget.records)
        return;
    auto decoded = analyze(child, format, budget, stop);
    if (!active())
        return;
    if (decoded.status != Status::Complete) {
        a.description += " · Child trace unavailable within budget";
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
                    parent,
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
