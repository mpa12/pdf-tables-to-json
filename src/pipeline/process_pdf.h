#pragma once
#include <filesystem>
#include <cstddef>
#include <iostream>
#include <stdexcept>

namespace parsing::process_pdf {
namespace fs = std::filesystem;
void process_pdf(const fs::path& input, size_t workers = 2);
} // namespace parsing::process_pdf
