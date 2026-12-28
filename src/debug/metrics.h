#pragma once
#include "pipeline/pdf_extract_tables.h"
#include <nlohmann/json.hpp>

namespace parsing::debug {
[[nodiscard]] const char* coverage_name(process_pdf::Coverage state);
[[nodiscard]] const char* orientation_status(const process_pdf::detail::TableOrientation& decision);
[[nodiscard]] nlohmann::json orientation_record(const process_pdf::OrientationMetrics& record);

// Common, text-free fields for measurements and the private streamed trace.
// Add each source page once. Keep only the counters, never the page details.
class MetricTotals {
  public:
    MetricTotals();
    [[nodiscard]] nlohmann::json add(const process_pdf::PageResult& result,
                                     const process_pdf::PageMetrics& page);
    [[nodiscard]] const nlohmann::json& summary() const { return totals_; }

  private:
    nlohmann::json totals_;
};
} // namespace parsing::debug
