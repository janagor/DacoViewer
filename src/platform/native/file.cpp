#include "file.h"
#include <algorithm>
#ifdef _WIN32
#  include <fstream>
#else
#  include <fcntl.h>
#  include <sys/stat.h>
#  include <unistd.h>
#  include <cerrno>
#endif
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
        : m_path(std::move(path)), m_pages(std::clamp<size_t>(pages, 1, 128))
    {
        std::error_code error;
        if (!fs::is_regular_file(m_path, error))
            return;
#ifdef _WIN32
        m_stream.open(m_path, std::ios::binary);
        if (!m_stream)
            return;
#else
        // The path can change between the preflight check and open. Never
        // wait for a FIFO writer, and check the actual descriptor as well.
        m_file.fd = ::open(m_path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOCTTY);
        if (m_file.fd < 0 || ::fstat(m_file.fd, &m_identity) || !S_ISREG(m_identity.st_mode))
            return;
#endif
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
#ifndef _WIN32
        struct stat pathStatus{ };
        m_ok = m_ok && ::stat(m_path.c_str(), &pathStatus) == 0
                && pathStatus.st_dev == m_identity.st_dev && pathStatus.st_ino == m_identity.st_ino;
#endif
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
                if (!loadPage(start, page) || !valid()) {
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
    bool loadPage(Offset start, Bytes &page)
    {
#ifdef _WIN32
        m_stream.seekg(std::streamoff(start));
        return bool(
                m_stream.read(reinterpret_cast<char *>(page.data()), std::streamsize(page.size())));
#else
        size_t done = 0;
        while (done < page.size()) {
            auto count =
                    ::pread(m_file.fd, page.data() + done, page.size() - done, off_t(start + done));
            if (count < 0 && errno == EINTR)
                continue;
            if (count <= 0)
                return false;
            done += size_t(count);
        }
        return true;
#endif
    }
#ifdef _WIN32
    std::ifstream m_stream;
#else
    struct Descriptor
    {
        int fd = -1;
        Descriptor() = default;
        Descriptor(const Descriptor &) = delete;
        Descriptor &operator=(const Descriptor &) = delete;
        ~Descriptor()
        {
            if (fd >= 0)
                ::close(fd);
        }
    } m_file;
    struct stat m_identity{ };
#endif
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
