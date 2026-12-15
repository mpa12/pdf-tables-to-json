#pragma once

#include <charconv>
#include <stdexcept>
#include <string_view>
#include <type_traits>

namespace parsing::cli {

// Parse unsigned decimal syntax; option-specific ranges belong to the core validators.
template <typename Integer>
Integer parse_unsigned_decimal(std::string_view value, const char* message) {
    static_assert(std::is_integral_v<Integer> && !std::is_same_v<Integer, bool>);
    if (value.empty() || value.find_first_not_of("0123456789") != std::string_view::npos) {
        throw std::runtime_error(message);
    }
    Integer result = 0;
    const auto parsed = std::from_chars(value.data(), value.data() + value.size(), result);
    if (parsed.ec == std::errc::result_out_of_range) throw std::out_of_range(message);
    if (parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size()) {
        throw std::runtime_error(message);
    }
    return result;
}

} // namespace parsing::cli
