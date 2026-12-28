#pragma once
#include <filesystem>

namespace quality {
// Create a new directory containing the synthetic PDFs and their visible labels.
void write_office_fixture(const std::filesystem::path& directory);
} // namespace quality
