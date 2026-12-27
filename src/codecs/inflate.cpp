#include "collector.h"
#include "pngdata.h"
#include "driver.h"
#include <dacoexec/deflate_decoder.hpp>
#include <dacoexec/zlib_decoder.hpp>
#include <dacoexec/gzip_decoder.hpp>
#include <memory>

namespace dacoviewer {
namespace {
Range range(trace::interval interval)
{
    return { interval.begin_, interval.end_ };
}
std::string_view name(trace::part part)
{
    static constexpr std::string_view labels[] = {
        "BFINAL",       "BTYPE",  "Alignment", "LEN",     "NLEN",          "End of block",
        "Padding",      "HLIT",   "HDIST",     "HCLEN",   "Ordered width", "Width symbol",
        "Repeat extra", "Method", "Window",    "Flags",   "Signature",     "Metadata",
        "XLEN",         "Extra",  "Filename",  "Comment", "FHCRC",         "Adler-32",
        "CRC32",        "ISIZE"
    };
    return labels[size_t(part)];
}
struct Translator
{
    std::array<Offset, 4> scopes{ };
    size_t depth = 0;
    void append(const trace::event &event, Analysis &a, const Limits &limits)
    {
        Node node;
        node.bits = range(event.bits_);
        node.order = Order::Lsb;
        node.sequence = event.sequence_;
        node.member = event.member_;
        node.block = event.block_;
        node.parent = depth ? scopes[depth - 1] : 0;
        auto &data = event.data_;
        if (auto *scope = std::get_if<trace::scope>(&data)) {
            if (scope->boundary_ == trace::boundary::end) {
                if (depth) {
                    auto id = scopes[--depth];
                    if (id) {
                        auto &parent = a.nodes.at(id - 1);
                        parent.bits = node.bits;
                        parent.output = range(event.bytes_);
                        parent.mapping = Mapping::Enclosing;
                    }
                }
                return;
            }
            static constexpr std::string_view layers[] = { "Stream", "Member", "Payload", "Block" };
            node.kind = Kind::Scope;
            node.label = layers[size_t(scope->layer_)];
            node.value = event.block_ ? event.block_ : event.member_;
            if (depth < scopes.size())
                scopes[depth++] = a.add(node, limits);
            return;
        }
        if (auto *field = std::get_if<trace::field_value>(&data)) {
            node.label = name(field->part_);
            node.value = field->value_;
        } else if (auto *table = std::get_if<trace::table>(&data)) {
            node.kind = Kind::Table;
            static constexpr std::string_view alphabets[] = { "Code lengths",
                                                              "Literal / length table",
                                                              "Distance table" };
            node.label = alphabets[size_t(table->alphabet_)];
            node.value = table->fixed_;
            for (auto width : table->widths_)
                node.widths.push_back(uint8_t(width));
        } else if (auto *token = std::get_if<trace::token>(&data)) {
            node.kind = Kind::Packet;
            static constexpr std::string_view operations[] = { "Stored", "Literal", "Match" };
            node.label = operations[size_t(token->operation_)];
            node.value = token->operation_ == trace::operation::literal
                    ? token->literal_length_.value_
                    : token->length_;
            node.output = range(event.bytes_);
            node.dependency = range(token->source_);
            node.codeBits = range(token->literal_length_.bits_);
            node.distanceBits = range(token->distance_code_.bits_);
            node.mapping = Mapping::Exact;
        } else if (auto *integrity = std::get_if<trace::integrity>(&data)) {
            node.kind = Kind::Integrity;
            node.label = name(integrity->part_);
            node.value = integrity->expected_;
            node.output = range(event.bytes_);
            node.mapping = Mapping::Enclosing;
            node.text = integrity->passed() ? "Check passed" : "Check failed";
        } else {
            node.kind = Kind::End;
            node.label = "End";
            node.output = range(event.bytes_);
            node.mapping = Mapping::Enclosing;
        }
        a.add(std::move(node), limits);
    }
};
template <class Decoder>
void inflate(Source &source, Analysis &a, const Limits &limits, StopToken stop)
{
    auto codec = std::make_unique<Decoder>();
    auto collector = std::make_unique<Collector>();
    auto reset = codec->reset({ limits.output });
    if (auto error = reset.error_if())
        return codecError(a, *error);
    Translator translator;
    // The browser yields only between steps, never inside an observer.
#ifndef __EMSCRIPTEN__
    collector->stop = stop;
#endif
    drive(source, a, limits, stop, *codec,
          [&](auto input, bool final, auto output, unsigned quota) {
              if (!limits.observe)
                  return codec->step(input, final, output, std::min(quota, 16u));
              collector->count = 0;
              // Replay skips early events after translation. Keep walking past
              // those until either retention bound is actually reached.
              const auto remaining = a.remainingRecords(limits);
              collector->remaining =
                      (limits.detailFrom && remaining) || limits.pngTrace ? SIZE_MAX : remaining;
              auto result = codec->step(input, final, output, std::min(quota, 16u), *collector);
              for (size_t i = 0; i < collector->count; ++i) {
                  auto &event = collector->entries[i].event;
                  if (limits.pngTrace)
                      limits.pngTrace->append(event);
                  if (!limits.pngTrace || a.remainingRecords(limits))
                      translator.append(event, a, limits);
                  else
                      a.omit(event.sequence_);
              }
              return result;
          });
    auto observation = codec->observation();
    if (collector->dropped)
        a.omit(collector->dropped);
    a.omit(observation.first_omitted_, observation.omitted_);
    if (observation.error_) {
        auto cancelled = a.status == Status::Cancelled;
        codecError(a, *observation.error_);
        if (cancelled)
            a.status = Status::Cancelled;
    }
    if (collector->invalid)
        a.fail(Status::Internal, "Unexpected decoder event sequence");
    for (auto &node : a.nodes)
        if (node.kind == Kind::Packet && node.output.begin < node.output.end
            && node.output.end <= a.verified)
            node.verified = true;
}
} // namespace
void decodeDeflate(Source &s, Analysis &a, const Limits &l, StopToken stop)
{
    static_assert(dacoexec::deflate::decoder_revision == 1);
    inflate<dacoexec::deflate::decoder>(s, a, l, stop);
}
} // namespace dacoviewer
namespace dacoviewer {
void decodeZlib(Source &s, Analysis &a, const Limits &l, StopToken stop)
{
    static_assert(dacoexec::zlib::decoder_revision == 1);
    inflate<dacoexec::zlib::decoder>(s, a, l, stop);
}
} // namespace dacoviewer
namespace dacoviewer {
void decodeGzip(Source &s, Analysis &a, const Limits &l, StopToken stop)
{
    static_assert(dacoexec::gzip::decoder_revision == 1);
    inflate<dacoexec::gzip::decoder>(s, a, l, stop);
    if (a.status == Status::Complete && (!a.members || a.verified != a.delivered))
        return a.fail(Status::Internal, "Incomplete gzip verification");
    for (auto &node : a.nodes) {
        if (node.label == "Member" && node.member <= a.members && node.output.end <= a.verified)
            node.verified = true;
        if (node.label != "Filename" && node.label != "Comment" && node.label != "Extra"
            && node.label != "Metadata")
            continue;
        if (stop.stop_requested())
            return a.fail(Status::Cancelled, "Cancelled");
        Byte data[64]{ };
        auto count = std::min<Offset>(64, node.bits.length() / 8);
        auto bytes = std::span(data).first(size_t(count));
        if (auto status = readExact(s, node.bits.begin / 8, bytes, stop);
            status != Status::Complete)
            return a.fail(status, "Metadata read incomplete");
        constexpr char digits[] = "0123456789abcdef";
        std::string text;
        for (auto byte : bytes) {
            auto value = std::to_integer<unsigned>(byte);
            if (value >= 32 && value <= 126 && value != '\\')
                text += char(value);
            else {
                text += "\\x";
                text += digits[value / 16];
                text += digits[value % 16];
            }
        }
        if (count * 8 < node.bits.length())
            text += "…";
        if (a.extraMetadata + text.size() + a.nodes.size() * (sizeof(Node) + 160) <= l.metadata) {
            a.extraMetadata += text.size();
            node.text = std::move(text);
        } else
            a.omit(node.sequence);
    }
}
} // namespace dacoviewer
