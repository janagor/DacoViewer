#ifndef DACOVIEWER_SESSION_H
#define DACOVIEWER_SESSION_H
#include <dacoviewer/qoi.h>
#include <memory>
#include <variant>
#ifndef __EMSCRIPTEN__
#  include <filesystem>
#endif
namespace dacoviewer {
struct Candidate
{
    Format format;
    size_t block;
    Bytes wire{ };
    Status status = Status::Unsupported;
    Offset framing = 0, unknown = 0;
    bool partial = false;
    double milliseconds = 0;
};
struct Job
{
    Offset generation;
#ifdef __EMSCRIPTEN__
    std::string path;
#else
    std::filesystem::path path;
#endif
    Format format = Format::Auto;
    Limits limits{ };
    Offset replayGeneration = 0;
    bool compare = false;
    Bytes candidate{ };
    int pngFilter = -2; // Image run: -1 restores the original, QOI uses 0 to encode.
};
struct PageReply
{
    Offset generation, offset;
    Bytes data;
};
using Snapshot = std::shared_ptr<const Analysis>;
struct Comparison
{
    Offset generation;
    std::vector<Candidate> candidates;
};
using Reply = std::variant<Snapshot, PageReply, Comparison, PngReply>;

} // namespace dacoviewer
#endif
