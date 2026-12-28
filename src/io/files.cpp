#include "io/files.h"
#include <cstdlib>
#include <cerrno>
#include <system_error>
#include <vector>
#include <unistd.h>

#include <stdexcept>

namespace parsing::io {
void require_relative_pdf(const std::filesystem::path& input) {
    if (input.is_absolute() || !std::filesystem::is_regular_file(input))
        throw std::runtime_error("Pass a relative path to an existing PDF file.");
}

void prepare_output(const std::filesystem::path& output) {
    if (output.has_parent_path()) std::filesystem::create_directories(output.parent_path());
    if (std::filesystem::exists(std::filesystem::symlink_status(output)))
        throw std::runtime_error("Output already exists; move or remove it first: " +
                                 output.string());
}

Temporary::Temporary(const std::string& pattern, bool directory, const char* error) {
    std::vector<char> name(pattern.begin(), pattern.end());
    name.push_back('\0');
    if (directory) {
        if (!mkdtemp(name.data())) throw std::system_error(errno, std::generic_category(), error);
    } else {
        const int fd = mkstemp(name.data());
        if (fd < 0) throw std::system_error(errno, std::generic_category(), error);
        if (close(fd) != 0) {
            const int failure = errno;
            unlink(name.data());
            throw std::system_error(failure, std::generic_category(), error);
        }
    }
    try {
        path_ = name.data();
    } catch (...) {
        // The destructor cannot run if storing the path fails.
        if (directory)
            rmdir(name.data());
        else
            unlink(name.data());
        throw;
    }
}
Temporary::~Temporary() noexcept {
    try {
        std::error_code ignored;
        std::filesystem::remove_all(path_, ignored);
    } catch (...) {
        // Even the error_code overload can throw on allocation failure.
    }
}
void publish(const std::filesystem::path& source, const std::filesystem::path& output) {
    std::filesystem::create_hard_link(source, output);
}
} // namespace parsing::io
