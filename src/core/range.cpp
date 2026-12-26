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

/*!
    \class dacoviewer::Source
    \inmodule DacoViewer
    \brief A fixed-size byte stream with caller-owned destination buffers.
    A nonterminal short read never certifies EOF. Keep this object alive for the entire scan.
*/

/*!
    \class dacoviewer::Analysis
    \inmodule DacoViewer
    \brief Owned records, validation status and bounded plaintext preview.
    Wire coordinates are half-open bit ranges. Output coordinates count bytes.
    A stream can have a verified prefix even if a later record fails.
*/

/*!
    \class dacoviewer::Limits
    \inmodule DacoViewer
    \brief Session budgets in bytes, record counts and per-step work units.
    Exhausted retention limits omit detail. Input and output limits stop validation.
*/
