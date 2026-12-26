#include "file.h"
#include <algorithm>
#include <fstream>
#include <list>
#include <utility>
namespace dacoviewer {
namespace fs = std::filesystem;
namespace {
constexpr size_t pageSize = 65536;
struct Page
{
    Offset number;
    Bytes bytes;
};
class File final : public Source
{
public:
    File(fs::path path, size_t pages)
        : m_path(std::move(path)),
          m_stream(m_path, std::ios::binary),
          m_pages(std::clamp<size_t>(pages, 1, 128))
    {
        std::error_code error;
        if (!m_stream || !fs::is_regular_file(m_path, error))
            return;
        m_stamp = fs::last_write_time(m_path, error);
        if (error)
            return;
        auto length = fs::file_size(m_path, error);
        if (error || !bitCount(length) || !std::in_range<std::streamoff>(length))
            return;
        m_size = length;
        m_ok = true;
    }
    Offset size() const override { return m_size; }
    bool valid() const override
    {
        std::error_code error;
        m_ok = m_ok && fs::file_size(m_path, error) == m_size && !error
                && fs::last_write_time(m_path, error) == m_stamp && !error;
        return m_ok;
    }
    Read read(Offset offset, std::span<Byte> target) override
    {
        if (offset > m_size || !valid())
            return { ReadStatus::Error };
        size_t written = 0;
        while (written < target.size() && offset < m_size) {
            auto number = offset / pageSize;
            auto found = std::ranges::find(m_cache, number, &Page::number);
            if (found == m_cache.end()) {
                if (m_cache.size() == m_pages)
                    m_cache.pop_back();
                auto start = number * pageSize;
                Bytes page(size_t(std::min<Offset>(pageSize, m_size - start)));
                m_stream.seekg(std::streamoff(start));
                if (!m_stream.read(reinterpret_cast<char *>(page.data()),
                                   std::streamsize(page.size()))
                    || !valid()) {
                    m_ok = false;
                    return { ReadStatus::Error };
                }
                m_cache.push_front({ number, std::move(page) });
            } else
                m_cache.splice(m_cache.begin(), m_cache, found);
            auto data = std::span(m_cache.front().bytes).subspan(offset % pageSize);
            auto count = std::min(data.size(), target.size() - written);
            std::ranges::copy(data.first(count), target.subspan(written).begin());
            offset += count;
            written += count;
        }
        return { written == target.size() ? ReadStatus::Ready
                         : written        ? ReadStatus::Short
                                          : ReadStatus::Eof,
                 written };
    }

private:
    fs::path m_path;
    std::ifstream m_stream;
    size_t m_pages;
    std::list<Page> m_cache;
    fs::file_time_type m_stamp;
    Offset m_size = 0;
    mutable bool m_ok = false;
};
} // namespace
std::unique_ptr<Source> openFile(const fs::path &path, size_t pages)
{
    auto file = std::make_unique<File>(path, pages);
    if (!file->valid())
        return { };
    return file;
}
} // namespace dacoviewer
