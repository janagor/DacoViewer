#ifndef DACOVIEWER_FILE_H
#define DACOVIEWER_FILE_H
#include <dacoviewer/source.h>
#include <filesystem>
#include <memory>

namespace dacoviewer {
std::unique_ptr<Source> openFile(const std::filesystem::path &path, size_t pages = 128);
}
#endif
