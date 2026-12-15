#pragma once

#include <cstdlib>
#include <filesystem>
#include <stdexcept>

namespace test_support {

class WorkingDirectory {
  public:
    WorkingDirectory() : previous_(std::filesystem::current_path()) {
        char pattern[] = "/tmp/parsing-test-XXXXXX";
        if (!mkdtemp(pattern)) throw std::runtime_error("Cannot create test directory");
        directory_ = pattern;
        try {
            std::filesystem::current_path(directory_);
        } catch (...) {
            std::filesystem::remove_all(directory_);
            throw;
        }
    }

    ~WorkingDirectory() {
        std::error_code error;
        std::filesystem::current_path(previous_, error);
        std::filesystem::remove_all(directory_, error);
    }

    WorkingDirectory(const WorkingDirectory&) = delete;
    WorkingDirectory& operator=(const WorkingDirectory&) = delete;

  private:
    std::filesystem::path previous_;
    std::filesystem::path directory_;
};

} // namespace test_support
