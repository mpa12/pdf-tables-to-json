#pragma once
#include "ocr/cell_quality.h"
#include <map>
#include <string_view>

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
Content classify(std::string_view text);

class ColumnProfile {
    std::map<Content, size_t> counts;
    size_t samples = 0;

  public:
    void observe(std::string_view text, size_t row);
    Content type() const;
};

constexpr double profile_score = 85;
bool suspect(const Candidate& first, Content type);
size_t select_contextual(const std::vector<Candidate>& candidates, Content type);
} // namespace parsing::text_layer_pdf
