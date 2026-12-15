#pragma once
#include <string>
#include <vector>

namespace parsing::io {
// No shell expansion. Callers retain control over diagnostics and nonzero exits.
int run_process(const std::string& executable, const std::vector<std::string>& arguments,
                bool search_path, const std::string& start_error, const std::string& wait_error);
} // namespace parsing::io
