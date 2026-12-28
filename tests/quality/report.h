#pragma once
#include "pipeline/pdf_extract_tables.h"
#include <nlohmann/json.hpp>

namespace quality {
// Both inputs are in source order from the same measure_pdf call.
[[nodiscard]] nlohmann::json
make_report(const parsing::process_pdf::ProcessingResult& result,
            const std::vector<parsing::process_pdf::PageMetrics>& pages, size_t workers,
            double total_ms, const nlohmann::json* orientation_labels = nullptr);

[[nodiscard]] nlohmann::json
score_orientations(const std::vector<parsing::process_pdf::PageMetrics>& pages,
                   const nlohmann::json& labels);
} // namespace quality
