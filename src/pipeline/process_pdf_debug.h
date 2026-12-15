#pragma once
#include <cerrno>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <sys/wait.h>
#include <unistd.h>

namespace parsing::process_pdf_debug {
namespace fs = std::filesystem;
void run_stage(const fs::path& executable, const fs::path& input);
void process_pdf_debug(const fs::path& input, const fs::path& binaries);
} // namespace parsing::process_pdf_debug
