#include <dacoviewer/qoi.h>
#include <charconv>
#include "vectors.h"
#include "sparse.h"
#include <iostream>
#include <sstream>

using namespace dacoviewer;

namespace {
// Shared native/Wasm semantic snapshot. Include ranges and values as well
// as sample bytes so a correct length alone cannot hide a mapping change.
std::string semantic(const Analysis &a)
{
    std::ostringstream out;
    out << a.unit << "," << a.verified << "," << a.stats.framing << "," << a.stats.packet << ","
        << a.stats.unknown << ",";
    constexpr char hex[] = "0123456789abcdef";
    for (auto byte : a.preview) {
        auto n = std::to_integer<unsigned>(byte);
        out << hex[n / 16] << hex[n % 16];
    }
    for (auto &node : a.nodes) {
        if (node.id != 1 && node.kind != Kind::Unit && node.kind != Kind::Packet
            && node.kind != Kind::Integrity)
            continue;
        out << " " << unsigned(node.kind) << ":" << node.bits.begin << "-" << node.bits.end << "/"
            << node.output.begin << "-" << node.output.end << "/" << node.value;
    }
    return out.str();
}
struct Fixture
{
    std::string_view wire;
    Format format;
    Offset verified;
    Range token;
};
constexpr Fixture corpus[] = {
    { "44524c3100000000010400000002000000f1080d9b8141ff000000000000000000000000",
      Format::Drl,
      4,
      { 168, 184 } },
    { "72040c0800", Format::Deflate, 0, { 21, 33 } },
    { "789c72040c0800028e0105", Format::Zlib, 4, { 37, 49 } },
    { "1f8b08000000000002ff72040c0800f1080d9b04000000", Format::Gzip, 4, { 101, 113 } }
};
} // namespace
int main()
{
    Memory mixed(vectorBytes("mixed.qoi"));
    auto image = analyze(mixed);
    if (!image.qoiData || image.qoi->packets != 5 || image.qoi->runPixels != 3)
        return 9;
    PngQuery pixel;
    pixel.pixel.x = 6;
    auto last = explainQoi(*image.qoiData, pixel);
    if (!last.qoi || last.qoi->before[12] != QoiSlot{ 0x0a141e28, 0 }
        || last.qoi->packet.file != Range{ 23, 24 })
        return 10;
    pixel.locate = Locate::FileBit;
    pixel.at = 22 * 8 + 7;
    auto run = explainQoi(*image.qoiData, pixel);
    if (!run.qoi || run.qoi->packet.pixels != Range{ 3, 6 } || run.rgba != 0x0d162328)
        return 11;
    std::cout << "mixed.qoi INDEX 12 from (0,0), RUN [3,6) @ 22\n";
    Memory worked(vectorBytes("worked.png"));
    auto png = analyze(worked);
    if (!png.pngData)
        return 7;
    PngQuery q;
    q.pixel = { 1, 1 };
    auto r = explainPng(*png.pngData, q);
    if (r.sample != 120 || r.prediction != 110 || r.residual != 10 || r.filtered != 11
        || r.neighborhood[12].sample != 120 || r.neighborhood[11].sample != 110
        || r.neighborhood[7].sample != 90 || r.neighborhood[13].rgba != 0 || r.channels[0] != 120
        || r.neighborhood[12].channels != std::array<unsigned, 4>{ 120, 12, 14, 0 }
        || r.pixelBytes.size() != 3 || r.pixelBytes[2].producer.number != 14
        || r.pixelBytes[1].residual != 2 || r.pixelBytes[2].result != 14
        || r.header.bits.size() != 3 || r.eob.bits != "0000000" || r.eob.fragments.empty()
        || r.scan.at(11).line != 1 || r.token.bits != Range{ 107, 115 }
        || r.fragments != std::vector<Range>{ { 1683, 1688 }, { 1784, 1787 } })
        return 8;
    std::cout << "worked.png (1,1) R=120 prediction=110 residual=10 IDAT=107-115 "
                 "file=1683-1688,1784-1787\n";
    for (auto format : { Format::Zip, Format::Tiff }) {
        Sparse source(format);
        Limits limits;
        bool zip = format == Format::Zip;
        limits.unit = zip ? 2 : 1;
        limits.input = 128 << 10;
        auto a = analyze(source, Format::Auto, limits);
        Bytes expected = zip
                ? Bytes{ Byte{ 'A' }, Byte{ 'B' }, Byte{ 'C' }, Byte{ 'D' } }
                : Bytes{ Byte{ 255 }, Byte{ }, Byte{ }, Byte{ 255 }, Byte{ }, Byte{ } };
        if (a.status != Status::Complete || a.format != format || a.preview != expected
            || a.verified != (zip ? 4u : 0u) || source.total > limits.input * 3
            || !std::ranges::any_of(a.nodes, [zip](const auto &node) {
                   if (zip)
                       return node.kind == Kind::Packet
                               && node.bits.begin >= (Sparse::gap + 73) * 8;
                   return node.label == "Strip offsets 273 [0]" && node.value == Sparse::gap + 16
                           && node.bits.begin == (Sparse::gap + 164) * 8;
               }))
            return 6;
    }
    static constexpr std::pair<std::string_view, std::string_view> expected[] = {
#include "semantic.inc"
    };
    static_assert(std::size(expected) == std::size(examples));
    size_t index = 0;
    for (auto &sample : examples) {
        Memory source(vectorBytes(sample.name));
        Limits limits;
        limits.unit = sample.unit;
        limits.dictionary = 4096;
        auto a = analyze(source, sample.mode, limits);
        std::cout << sample.name << " status=" << int(a.status) << " " << a.diagnostic
                  << " delivered=" << a.delivered << " verified=" << a.verified
                  << " nodes=" << a.nodes.size() << " " << a.description << "\n";
        auto [path, reference] = expected[index++];
        auto actual = semantic(a);
        if (path != sample.name || reference != actual) {
            std::cerr << sample.name << " semantic mismatch\n" << actual << "\n";
            return 5;
        }
        if (a.status != Status::Complete || a.format != sample.format
            || a.delivered != sample.length || a.preview.size() != sample.length)
            return 4;
    }
    for (auto &fixture : corpus) {
        Bytes bytes;
        for (size_t i = 0; i < fixture.wire.size(); i += 2) {
            unsigned value = 0;
            auto at = fixture.wire.data() + i;
            if (std::from_chars(at, at + 2, value, 16).ec != std::errc{ })
                return 1;
            bytes.push_back(Byte(value));
        }
        Memory source(bytes);
        for (auto page : { 1u, 7u, 65536u }) {
            Limits limits;
            limits.page = page;
            auto a = analyze(source, fixture.format, limits);
            if (a.status != Status::Complete || a.verified != fixture.verified
                || a.preview != Bytes(4, Byte{ 65 }) || a.stats.plain.frequency[65] != 4
                || a.stats.wire.count != bytes.size())
                return 2;
            bool mapped = false;
            for (auto &node : a.nodes)
                if (node.bits == fixture.token && node.mapping == Mapping::Exact
                    && node.output.contains(3))
                    mapped = true;
            if (!mapped)
                return 3;
            if (page == 1)
                std::cout << fixture.wire << " verified=" << a.verified
                          << " decoded=AAAA last-token=" << fixture.token.begin << ','
                          << fixture.token.end << '\n';
        }
    }
}
