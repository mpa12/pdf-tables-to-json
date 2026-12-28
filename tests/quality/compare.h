#pragma once
#include <nlohmann/json.hpp>

namespace quality {
nlohmann::json compare(const nlohmann::json& expected, const nlohmann::json& actual);
}
