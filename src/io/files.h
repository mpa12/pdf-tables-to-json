#pragma once
#include <filesystem>
#include <string>

namespace parsing::io {
// Positional tools other than the fast pipeline require a relative input.
void require_relative_pdf(const std::filesystem::path& input);
void prepare_output(const std::filesystem::path& output);
// Owns a unique file/directory beside the destination; cleanup never throws.
class Temporary {
  public:
    [[nodiscard]] static Temporary file(const std::string& pattern, const char* error) {
        return Temporary(pattern, false, error);
    }
    [[nodiscard]] static Temporary directory(const std::string& pattern, const char* error) {
        return Temporary(pattern, true, error);
    }
    Temporary(const std::string& pattern, bool directory, const char* error);
    ~Temporary() noexcept;
    Temporary(const Temporary&) = delete;
    Temporary& operator=(const Temporary&) = delete;
    [[nodiscard]] const std::filesystem::path& path() const noexcept { return path_; }

  private:
    std::filesystem::path path_;
};
// Atomic, same-filesystem publication. Existing files and symlinks are never replaced.
void publish(const std::filesystem::path& source, const std::filesystem::path& output);
} // namespace parsing::io
