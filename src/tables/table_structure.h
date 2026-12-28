#pragma once
#include "tables/pdf_extract_tables_from_text_layer.h"
#include <cstddef>
#include <optional>
#include <vector>

namespace parsing::tables_to_json {
enum class Confidence { unlikely, ambiguous, strong };
struct Structure {
    Confidence confidence = Confidence::unlikely;
    size_t cells = 0, shared = 0, corners = 0, tees = 0, crosses = 0, ends = 0;
    size_t repeated_x = 0, repeated_y = 0, aligned_rows = 0, aligned_columns = 0;
    double support = 0, open_fraction = 0, margin = 0;
};
// Optional trace output, indexed by grid group, not by graph traversal order.
using GroupConfidence = std::vector<std::optional<Confidence>>;
// Source grayscale, repaired mask and detected segments share the same pixel frame.
[[nodiscard]] std::vector<Structure>
analyze_structure(const Grid& grid, const line_detection::Result& lines, const cv::Mat& mask,
                  const cv::Mat& gray, double dpi, GroupConfidence* groups = nullptr);
} // namespace parsing::tables_to_json
