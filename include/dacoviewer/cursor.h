#ifndef DACOVIEWER_CURSOR_H
#define DACOVIEWER_CURSOR_H
#include <dacoviewer/source.h>
#include <bit>
namespace dacoviewer {
enum class Order { Msb, Lsb };
/*! Positioned in consumed bits. Failed reads leave the cursor unchanged. */
class Cursor
{
public:
    explicit Cursor(Source &source, Offset position = 0)
        : m_source(source), m_position(position) { }
    Offset position() const { return m_position; }
    std::optional<Offset> bits(unsigned width, Order traversal, Order significance);
    std::optional<Offset> field(unsigned bytes, std::endian endian);
    bool align();

private:
    Source &m_source;
    Offset m_position;
};
} // namespace dacoviewer
#endif
