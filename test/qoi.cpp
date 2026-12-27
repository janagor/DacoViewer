#include "vectors.h"
#include "worker.h"
#include <dacoviewer/qoi.h>
#include <catch2/catch_test_macros.hpp>
#include <thread>

using namespace dacoviewer;

namespace {
Bytes fixture(unsigned width, unsigned height, unsigned channels, const Bytes &packets)
{
    auto bytes = vectorBytes("mixed.qoi");
    bytes.resize(4);
    for (auto v : { width, height })
        for (auto shift : { 24, 16, 8, 0 })
            bytes.push_back(Byte((v >> shift) & 255));
    bytes.push_back(Byte(channels));
    bytes.push_back(Byte{ 1 });
    bytes.insert(bytes.end(), packets.begin(), packets.end());
    bytes.insert(bytes.end(), 7, Byte{ });
    bytes.push_back(Byte{ 1 });
    return bytes;
}
PngReply seek(const Analysis &a, Locate mode, Offset at)
{
    PngQuery q;
    q.locate = mode;
    q.at = at;
    return explainQoi(*a.qoiData, q);
}
} // namespace

TEST_CASE("QOI mixed walkthrough and exact reverse mapping survive omitted packets")
{
    Limits l;
    l.records = 0;
    l.metadata = 1;
    l.preview = 1;
    Memory input(vectorBytes("mixed.qoi"));
    auto image = analyze(input, Format::Qoi, l);
    REQUIRE(image.qoiData);
    CHECK(image.preview.size() == 1);
    CHECK(image.stats.packet == 80);
    CHECK(image.stats.framing == 176);
    CHECK(image.stats.unknown == 0);
    CHECK(image.nodes.empty());
    CHECK(image.qoi->counts == std::array<Offset, 6>{ 1, 1, 1, 1, 0, 1 });
    CHECK(image.qoi->runPixels == 3);
    auto last = seek(image, Locate::Sequence, 6);
    REQUIRE(last.qoi);
    CHECK(last.qoi->before[12] == QoiSlot{ 0x0a141e28, 0 });
    CHECK(last.qoi->packet.file == Range{ 23, 24 });
    CHECK(last.qoi->write == 12);
    CHECK(last.qoi->written().origin == 6);
    CHECK(last.qoi->previous == 0x0d162328);
    auto run = seek(image, Locate::Raster, 17);
    REQUIRE(run.qoi);
    CHECK(run.pixel == Pixel{ 4, 0, 1 });
    CHECK(run.qoi->packet.pixels == Range{ 3, 6 });
    CHECK(run.qoi->packet.file == Range{ 22, 23 });
    auto first = seek(image, Locate::Token, 0);
    REQUIRE(first.qoi);
    CHECK(first.qoi->previous == 255);
    CHECK(first.qoi->before[12] == QoiSlot{ });
    CHECK(first.qoi->written() == last.qoi->before[12]);
    CHECK(seek(image, Locate::Token, 1).qoi->delta == std::array<int, 3>{ 1, -1, 0 });
    CHECK(seek(image, Locate::Token, 2).qoi->delta == std::array<int, 3>{ 2, 3, 5 });
    for (auto &p : first.qoi->neighbors) {
        for (Offset bit = p.file.begin * 8; bit < p.file.end * 8; ++bit) {
            auto r = seek(image, Locate::FileBit, bit);
            REQUIRE(r.qoi);
            CHECK(r.qoi->packet == p);
            CHECK(r.sequence == p.pixels.begin);
        }
    }
    for (auto at : { 0, 13, 24, 31 })
        CHECK_FALSE(seek(image, Locate::FileBit, unsigned(at) * 8).qoi);
}

TEST_CASE("QOI preserves hidden alpha, untouched slots and collisions across rows")
{
    // Transparent black from uninitialized slot 7 writes slot 0. Red 64 also hashes to 0.
    Memory input(fixture(3, 2, 3,
                         { Byte{ 7 }, Byte{ 0xfe }, Byte{ 64 }, Byte{ }, Byte{ }, Byte{ 0x40 },
                           Byte{ 0xc0 }, Byte{ 0xff }, Byte{ }, Byte{ }, Byte{ }, Byte{ 255 },
                           Byte{ 0 } }));
    auto a = analyze(input);
    REQUIRE(a.qoiData);
    auto index = seek(a, Locate::Sequence, 0);
    REQUIRE(index.qoi);
    CHECK(index.qoi->before[7].origin == UINT64_MAX);
    CHECK(index.qoi->write == 0);
    CHECK(index.qoi->written() == QoiSlot{ 0, 0 });
    auto literal = seek(a, Locate::Sequence, 1);
    REQUIRE(literal.qoi);
    CHECK(literal.qoi->current == 0x40000000);
    CHECK(literal.qoi->write == 0);
    CHECK(literal.qoi->before[0] == index.qoi->written());
    auto copy = seek(a, Locate::Sequence, 3);
    REQUIRE(copy.qoi);
    CHECK(copy.pixel == Pixel{ 0, 1 });
    CHECK(copy.qoi->previous == 0x3efefe00);
    CHECK(copy.rgba == 0x3efefeff);
    CHECK(copy.qoi->packet.pixels.length() == 1);
    CHECK(seek(a, Locate::Sequence, 5).qoi->current == 0x40000000);
}

TEST_CASE("QOI replay restores cache and origins across checkpoint and RUN boundaries")
{
    Bytes packets{ Byte{ 0xfd }, Byte{ 0xc0 } };
    for (unsigned i = 0; i < 2048; ++i)
        packets.push_back(Byte(0x40 + i % 64));
    auto data = fixture(1, 63 + 2048, 4, packets);
    Memory source(data);
    auto a = analyze(source);
    Limits small;
    small.records = 1;
    small.metadata = 512;
    Memory again(data);
    auto b = analyze(again, Format::Auto, small);
    REQUIRE(a.qoiData);
    REQUIRE(b.qoiData);
    CHECK(seek(a, Locate::Sequence, 61).qoi->packet.pixels == Range{ 0, 62 });
    CHECK(seek(a, Locate::Sequence, 62).qoi->packet.pixels == Range{ 62, 63 });
    for (auto at : { 0, 1, 511, 512, 513, 1536, 2049, 2048, 1535, 511, 1, 0 }) {
        auto x = seek(a, Locate::Token, unsigned(at));
        REQUIRE(x.qoi);
        auto y = seek(b, Locate::FileBit, x.qoi->packet.file.begin * 8);
        REQUIRE(y.qoi);
        CHECK(x.qoi->packet == y.qoi->packet);
        CHECK(x.qoi->neighbors == y.qoi->neighbors);
        CHECK(x.qoi->before == y.qoi->before);
        CHECK(x.qoi->current == y.qoi->current);
        CHECK(x.qoi->previous == y.qoi->previous);
        CHECK(x.pixel == y.pixel);
        CHECK(x.qoi->replayFrom == unsigned(at / 512 * 512));
        CHECK(y.qoi->replayFrom == 0);
    }
}

TEST_CASE("QOI candidate preserves samples and layout while packet boundaries change")
{
    for (auto channels : { 3u, 4u }) {
        auto wire =
                fixture(2, 2, channels, { Byte{ 0xfe }, Byte{ }, Byte{ }, Byte{ }, Byte{ 0xc2 } });
        Memory source(wire);
        auto original = analyze(source);
        REQUIRE(original.qoiData);
        Bytes encoded;
        auto a = encodeQoi(*original.qoiData, { }, { }, 23, encoded);
        REQUIRE(a.qoiData);
        CHECK(a.generation == 23);
        CHECK(a.preview == original.preview);
        CHECK(a.verified == 0);
        CHECK(a.qoi->colorspace == 1);
        CHECK(a.qoi->channels == channels);
        CHECK(a.qoi->packets == 1);
        CHECK(a.qoi->runPixels == 4);
        CHECK(seek(a, Locate::Sequence, 3).qoi->packet.file == Range{ 14, 15 });
        CHECK(seek(original, Locate::Sequence, 3).qoi->packet.file == Range{ 18, 19 });
        CHECK(encoded.size() == 23);
        Bytes after(wire.size());
        CHECK(readExact(source, 0, after) == Status::Complete);
        CHECK(after == wire);
        Limits limited;
        limited.input = 20;
        CHECK_FALSE(encodeQoi(*original.qoiData, limited, { }, 24, encoded).qoi);
        CHECK(encoded.empty());
        std::stop_source cancelled;
        cancelled.request_stop();
        CHECK(encodeQoi(*original.qoiData, { }, cancelled.get_token(), 25, encoded).status
              == Status::Cancelled);
    }
}

TEST_CASE("QOI worker reopens the original after a failed candidate and drops stale requests")
{
    Worker worker;
    auto open = [&](Offset run, int filter) {
        Job job{ run, { }, Format::Qoi };
        job.pngFilter = filter;
        if (run == 1)
            job.candidate = vectorBytes("mixed.qoi");
        if (run == 2)
            job.limits.input = 1;
        worker.open(std::move(job));
    };
    auto wait = [&] {
        for (int i = 0; i < 2000; ++i) {
            if (auto message = worker.poll()) {
                if (!std::holds_alternative<PageReply>(*message))
                    return *message;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        throw std::runtime_error("Worker reply timed out");
    };
    open(1, -2);
    REQUIRE(std::get<Snapshot>(wait())->qoi);
    open(2, 0);
    CHECK_FALSE(std::get<Snapshot>(wait())->qoi);
    open(3, -1);
    REQUIRE(std::get<Snapshot>(wait())->qoi);
    worker.png({ 1, 3, 1, { 6, 0 } });
    for (unsigned i = 4; i < 14; ++i)
        open(i, i % 2 ? -1 : 0);
    auto restored = std::get<Snapshot>(wait());
    REQUIRE(restored->generation == 13);
    REQUIRE(restored->qoi);
    CHECK(restored->preview.size() == 28);
    worker.png({ 1, 3, 2, { 0, 0 } });
    worker.png({ 12, 13, 3, { 0, 0 } });
    worker.png({ 1, 13, 4, { 4, 0 } });
    auto selection = std::get<PngReply>(wait());
    REQUIRE(selection.qoi);
    CHECK(selection.request == 4);
    CHECK(selection.qoi->packet.file == Range{ 22, 23 });
    CHECK(selection.pixel.x == 4);
}

TEST_CASE("QOI limits retain proven structure and suppress pixel replay")
{
    Memory file(vectorBytes("mixed.qoi"));
    Limits l;
    l.input = 14;
    auto header = analyze(file, Format::Qoi, l);
    CHECK(header.status == Status::Limit);
    CHECK_FALSE(header.qoiData);
    REQUIRE_FALSE(header.nodes.empty());
    CHECK(header.nodes.front().label == "QOI header");
    l.input = 32;
    l.output = 5;
    auto limited = analyze(file, Format::Qoi, l);
    CHECK(limited.status == Status::Limit);
    CHECK_FALSE(limited.qoiData);
    CHECK(limited.nodes.back().label == "End marker");
    auto invalid = vectorBytes("mixed.qoi");
    invalid[22] = Byte{ 0xc4 };
    Memory stream(invalid);
    auto malformed = analyze(stream);
    CHECK_FALSE(malformed.qoiData);
    REQUIRE_FALSE(malformed.nodes.empty());
    CHECK(malformed.nodes.back().label == "Luma");
}
