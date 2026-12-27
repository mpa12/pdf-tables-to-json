#pragma once
#include "pipeline/pdf_extract_tables.h"
#include <optional>
#include <stdexcept>
#include <string_view>

namespace parsing::cli {
// After the required arguments, accept only an optional trailing --text-mode pair.
// A missing argument or misplaced flag is a usage error, not a bad mode value.
inline std::optional<process_pdf::TextMode> parse_text_mode(int argc, char** argv, int first) {
    using process_pdf::TextMode;
    if (argc == first) return TextMode::automatic;
    if (argc != first + 2 || std::string_view(argv[first]) != "--text-mode") return std::nullopt;
    const std::string_view value(argv[first + 1]);
    if (value == "auto") return TextMode::automatic;
    if (value == "native") return TextMode::native;
    throw std::invalid_argument("Text mode must be auto or native.");
}
} // namespace parsing::cli
