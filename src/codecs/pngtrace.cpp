#include "pngdata.h"
namespace dacoviewer {
using std::to_string;
namespace {
namespace tr = dacoexec::trace;
Range range(tr::interval r)
{
    return { r.begin_, r.end_ };
}
size_t segment(const PngData &d, Offset bit)
{
    return size_t(std::upper_bound(d.starts.begin(), d.starts.end(), bit) - d.starts.begin() - 1);
}
bool covers(const Instruction &t, Locate by, Offset at)
{
    if (by == Locate::Token)
        return t.number == at;
    if (by == Locate::Block)
        return t.block == at;
    return (by == Locate::FileBit ? t.bits : t.output).contains(at);
}
} // namespace
Read IdatSource::read(Offset at, std::span<Byte> target)
{
    if (at >= size())
        return { ReadStatus::Eof };
    auto i = segment(m_data, at * 8);
    auto wire = m_data.segments[i].begin + at - m_data.starts[i] / 8;
    auto n = size_t(std::min<Offset>(m_data.segments[i].end - wire, target.size()));
    std::copy_n(m_data.wire.data() + wire, n, target.data());
    return { n == target.size() ? ReadStatus::Ready : ReadStatus::Short, n };
}
std::vector<Range> PngData::fragments(Range bits, std::vector<Range> *chunks) const
{
    std::vector<Range> spans;
    for (auto i = segment(*this, bits.begin); bits.begin < bits.end && i < segments.size(); ++i) {
        auto first = segments[i].begin * 8 + bits.begin - starts[i];
        auto count = std::min(bits.length(), segments[i].end * 8 - first);
        spans.push_back({ first, first + count });
        if (chunks)
            chunks->push_back({ segments[i].begin - 8, segments[i].end + 4 });
        bits.begin += count;
    }
    return spans;
}
const Instruction *PngTrace::find(Locate by, Offset value) const
{
    auto it = std::lower_bound(tokens.begin(), tokens.end(), value,
                               [by](const Instruction &t, Offset v) {
                                   if (by == Locate::Token)
                                       return t.number < v;
                                   if (by == Locate::Block)
                                       return t.block < v;
                                   return (by == Locate::FileBit ? t.bits : t.output).end <= v;
                               });
    return it != tokens.end() && covers(*it, by, value) ? &*it : nullptr;
}
void PngTrace::append(const tr::event &e)
{
    // Count the entire stream even when the interactive index fills.
    auto *field = std::get_if<tr::field_value>(&e.data_);
    auto *scope = std::get_if<tr::scope>(&e.data_);
    auto *op = std::get_if<tr::token>(&e.data_);
    if (field && field->part_ == tr::part::block_type && field->value_ < 3) {
        ++totals.types[field->value_];
        ++totals.blocks;
    }
    // A legal empty stored block emits a zero-width extent at the
    // output cursor, possibly one past the last scanline.
    if (op && e.bytes_.begin_ == e.bytes_.end_)
        return;
    Instruction t;
    if (op) {
        ++totals.tokens;
        if (!complete && (!replay || adjacent.size() >= 65))
            return;
        t = { totals.tokens,
              e.sequence_,
              e.block_,
              range(e.bytes_),
              range(e.bits_),
              range(op->literal_length_.bits_),
              range(op->distance_code_.bits_),
              op->distance_,
              op->literal_length_.value_,
              op->distance_code_.value_ };
        // A replay's token window is block-local. A pixel can extend seven
        // instructions either side of any of its 25 entries. Keep that
        // neighborhood across blocks without retaining extra codebooks.
        if (replay) {
            if (!found && adjacent.size() >= 32)
                adjacent.pop_front();
            if (adjacent.size() < 65)
                adjacent.push_back(t);
        }
    }
    if (!complete)
        return;
    auto charge = [&](size_t n) {
        if (replay)
            return true;
        if (n > remaining)
            return complete = false;
        remaining -= n;
        return true;
    };
    if (scope && scope->layer_ == tr::layer::block) {
        if (scope->boundary_ == tr::boundary::begin) {
            if (replay) {
                if (found) {
                    complete = false;
                    return;
                }
                blocks.clear();
                tables.clear();
                tokens.clear();
                if (target == Locate::Block && at == e.block_)
                    found = true;
            }
            if (!charge(sizeof(Block) + sizeof(Codebook) + 128))
                return;
            blocks.push_back({ e.block_, range(e.bits_), range(e.bytes_) });
            tables.emplace_back();
        } else if (!blocks.empty()) {
            blocks.back().bits = range(e.bits_);
            blocks.back().output = range(e.bytes_);
        }
        return;
    }
    if (blocks.empty())
        return;
    auto &book = tables.back();
    if (op) {
        if (!charge(sizeof(Instruction) + 32))
            return;
        if (replay) {
            if (!found && tokens.size() >= 12)
                tokens.pop_front();
            found |= covers(t, target, at);
            if (tokens.size() >= 25)
                return;
        }
        tokens.push_back(t);
    } else if (auto *table = std::get_if<tr::table>(&e.data_)) {
        if (!charge(table->widths_.size()))
            return;
        auto &widths = book.widths[unsigned(table->alphabet_)];
        widths.assign(table->widths_.begin(), table->widths_.end());
    } else if (field) {
        if (field->part_ == tr::part::block_type)
            blocks.back().type = unsigned(field->value_);
        constexpr const char *names[] = { "BFINAL", "BTYPE",   "Alignment",   "LEN",   "NLEN",
                                          "EOB",    "Padding", "HLIT",        "HDIST", "HCLEN",
                                          "Width",  "Symbol",  "Repeat extra" };
        if (unsigned(field->part_) >= std::size(names))
            return;
        auto text = to_string(e.bits_.begin_) + "–" + to_string(e.bits_.end_) + " "
                + names[unsigned(field->part_)];
        if (field->part_ >= tr::part::ordered_width)
            text += "[" + to_string(field->index_) + "]";
        text += " = " + to_string(field->value_) + "\n";
        if (charge(text.size() * 2))
            book.construction += text;
        else if (field->part_ == tr::part::padding)
            omittedPadding = true;
    }
}
} // namespace dacoviewer
