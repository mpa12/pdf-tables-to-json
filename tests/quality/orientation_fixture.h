#pragma once
#include <filesystem>

namespace quality {
// Create matching native.pdf and scan.pdf, their common expected.json and physical labels.json.
void write_orientation_fixture(const std::filesystem::path& directory);
} // namespace quality
