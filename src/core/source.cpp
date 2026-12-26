#include <dacoviewer/source.h>
#include <algorithm>

namespace dacoviewer {
Read Memory::read(Offset offset, std::span<Byte> target)
{
    if (offset > size())
        return { ReadStatus::Error };
    auto count = std::min<Offset>(target.size(), size() - offset);
    std::ranges::copy(std::span(m_data).subspan(size_t(offset), size_t(count)), target.begin());
    return { count == target.size() ? ReadStatus::Ready
                     : count        ? ReadStatus::Short
                                    : ReadStatus::Eof,
             size_t(count) };
}
std::optional<Slice> Slice::make(Source &parent, Offset start, Offset length)
{
    if (start > parent.size() || length > parent.size() - start)
        return { };
    return Slice(parent, start, length);
}
Read Slice::read(Offset offset, std::span<Byte> target)
{
    if (offset > size())
        return { ReadStatus::Error };
    auto count = std::min<Offset>(target.size(), size() - offset);
    if (!count)
        return { target.empty() ? ReadStatus::Ready : ReadStatus::Eof };
    auto result = m_parent.read(m_start + offset, target.first(size_t(count)));
    if (count < target.size() && result.status == ReadStatus::Ready)
        result.status = ReadStatus::Short;
    return result;
}
} // namespace dacoviewer
