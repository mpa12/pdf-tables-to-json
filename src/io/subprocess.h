#pragma once
#include <string>
#include <vector>

namespace parsing::io {
// Only async-signal-safe operations are permitted between fork and exec.
[[noreturn]] void exit_child_error(const char* operation, int error, int status) noexcept;

// No shell expansion. Callers retain control over diagnostics and nonzero exits.
enum class ExecutableLookup { ExactPath, SearchPath };
[[nodiscard]] int run_process(const std::string& executable,
                              const std::vector<std::string>& arguments, bool search_path,
                              const std::string& start_error, const std::string& wait_error);
[[nodiscard]] inline int run_process(const std::string& executable,
                                     const std::vector<std::string>& arguments,
                                     ExecutableLookup lookup, const std::string& start_error,
                                     const std::string& wait_error) {
    return run_process(executable, arguments, lookup == ExecutableLookup::SearchPath, start_error,
                       wait_error);
}
} // namespace parsing::io
