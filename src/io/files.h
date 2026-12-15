#pragma once
#include <filesystem>
#include <string>

namespace parsing::io {
// Owns a unique file/directory beside the destination; cleanup never throws.
class Temporary {
  public:
    Temporary(const std::string& pattern, bool directory, const char* error);
    ~Temporary();
    Temporary(const Temporary&) = delete;
    Temporary& operator=(const Temporary&) = delete;
    const std::filesystem::path& path() const noexcept { return path_; }

  private:
    std::filesystem::path path_;
};
// Atomic, same-filesystem publication. Existing files and symlinks are never replaced.
void publish(const std::filesystem::path& source, const std::filesystem::path& output);
} // namespace parsing::io
