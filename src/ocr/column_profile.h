#pragma once
#include "ocr/cell_quality.h"
#include <cstddef>
#include <map>
#include <string_view>
#include <vector>

namespace parsing::text_layer_pdf {
enum class Content {
    Integer,
    Decimal,
    Currency,
    Percentage,
    Date,
    Identifier,
    Measurement,
    Text,
    Mixed,
    Unknown
};
[[nodiscard]] Content classify(std::string_view text);

class ColumnProfile {
    std::map<Content, size_t> counts;
    size_t samples = 0;

  public:
    void observe(std::string_view text, size_t row);
    [[nodiscard]] Content type() const;
};

constexpr double profile_score = 85;
[[nodiscard]] bool suspect(const Candidate& first, Content type);
[[nodiscard]] size_t select_contextual(const std::vector<Candidate>& candidates, Content type);
} // namespace parsing::text_layer_pdf
