#include "io/files.h"
#include <cstdlib>
#include <stdexcept>
#include <vector>
#include <unistd.h>

namespace parsing::io {
Temporary::Temporary(const std::string& pattern, bool directory, const char* error) {
    std::vector<char> name(pattern.begin(), pattern.end());
    name.push_back('\0');
    if (directory) {
        if (!mkdtemp(name.data())) throw std::runtime_error(error);
    } else {
        const int fd = mkstemp(name.data());
        if (fd < 0) throw std::runtime_error(error);
        close(fd);
    }
    path_ = name.data();
}
Temporary::~Temporary() {
    std::error_code ignored;
    std::filesystem::remove_all(path_, ignored);
}
void publish(const std::filesystem::path& source, const std::filesystem::path& output) {
    std::filesystem::create_hard_link(source, output);
}
} // namespace parsing::io
