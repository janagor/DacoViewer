#ifndef DACOVIEWER_STOP_H
#define DACOVIEWER_STOP_H
#ifdef __EMSCRIPTEN__
namespace dacoviewer {
// The single-threaded SDK omits std::stop_token.
struct StopToken
{
    bool (*poll)() = nullptr;
    bool stop_requested() const noexcept { return poll && poll(); }
};
} // namespace dacoviewer
#else
#  include <stop_token>
namespace dacoviewer {
using StopToken = std::stop_token;
}
#endif
#endif
