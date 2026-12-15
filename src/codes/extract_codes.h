#pragma once
#include <nlohmann/json.hpp>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>
#include <unistd.h>

namespace parsing::extract_codes {
namespace fs = std::filesystem;
using Json = nlohmann::ordered_json;
std::string trim(const std::string& value);
size_t value_count(const std::string& code);
Json extract_codes(const Json& tables);
void process_json(const fs::path& input);
} // namespace parsing::extract_codes
