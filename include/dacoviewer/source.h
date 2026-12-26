#ifndef DACOVIEWER_SOURCE_H
#define DACOVIEWER_SOURCE_H

#include <dacoviewer/range.h>
#include <span>
#include <vector>

namespace dacoviewer {
using Byte = std::byte;
using Bytes = std::vector<Byte>;
enum class ReadStatus { Ready, Short, Eof, Pending, Error };
struct Read
{
    ReadStatus status;
    size_t count = 0;
};

/*! Sources have a fixed byte length. Buffers belong to the caller.
    Read only count bytes. Short or pending reads need a retry, never imply EOF. */
class Source
{
public:
    virtual ~Source() = default;
    virtual Offset size() const = 0;
    virtual Read read(Offset offset, std::span<Byte> target) = 0;
    virtual bool valid() const { return true; }
};

class Memory final : public Source
{
public:
    explicit Memory(Bytes data) : m_data(std::move(data)) { }
    Offset size() const override { return m_data.size(); }
    Read read(Offset offset, std::span<Byte> target) override;

private:
    Bytes m_data;
};

/*! A checked view. The parent must outlive the slice. */
class Slice final : public Source
{
public:
    static std::optional<Slice> make(Source &parent, Offset start, Offset length);
    Offset size() const override { return m_length; }
    Read read(Offset offset, std::span<Byte> target) override;
    bool valid() const override { return m_parent.valid(); }

private:
    Slice(Source &parent, Offset start, Offset length)
        : m_parent(parent), m_start(start), m_length(length)
    {
    }
    Source &m_parent;
    Offset m_start;
    Offset m_length;
};
} // namespace dacoviewer
#endif
