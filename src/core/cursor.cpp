#include <dacoviewer/cursor.h>
namespace dacoviewer {
std::optional<Offset> Cursor::bits(unsigned width, Order traversal, Order significance)
{
    auto end = bitCount(m_source.size());
    if (width > 64 || !end || m_position > *end || width > *end - m_position)
        return { };
    if (!width)
        return 0;
    Byte bytes[9]{ };
    unsigned start = m_position % 8;
    auto buffer = std::span(bytes).first((start + width + 7) / 8);
    while (!buffer.empty()) {
        auto read =
                m_source.read(m_position / 8 + ((start + width + 7) / 8 - buffer.size()), buffer);
        if (!read.count || read.count > buffer.size()
            || (read.status != ReadStatus::Ready && read.status != ReadStatus::Short))
            return { };
        buffer = buffer.subspan(read.count);
    }
    Offset result = 0;
    for (unsigned i = 0; i < width; ++i) {
        auto index = start + i;
        auto shift = traversal == Order::Msb ? 7 - index % 8 : index % 8;
        auto value = (std::to_integer<Offset>(bytes[index / 8]) >> shift) & 1;
        result |= value << (significance == Order::Msb ? width - i - 1 : i);
    }
    m_position += width;
    return result;
}
std::optional<Offset> Cursor::field(unsigned bytes, std::endian endian)
{
    if (bytes > 8 || m_position % 8)
        return { };
    auto order = endian == std::endian::little ? Order::Lsb : Order::Msb;
    return bits(bytes * 8, order, order);
}
bool Cursor::align()
{
    return bits((8 - m_position % 8) % 8, Order::Lsb, Order::Lsb).has_value();
}
} // namespace dacoviewer
