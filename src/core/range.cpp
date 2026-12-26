#include <dacoviewer/range.h>

/*!
    \module DacoViewer
    \title DacoViewer
    The library accepts caller-owned sources and returns owned inspection records.
*/

/*!
    \namespace dacoviewer
    \inmodule DacoViewer
    \brief Value types and bounded operations for inspecting compressed streams.
*/

/*!
    \fn std::optional<Offset> dacoviewer::bitCount(Offset bytes)
    Converts \a bytes to a bit count. Returns an empty optional on overflow.
*/
static_assert(!dacoviewer::bitCount(UINT64_MAX));
