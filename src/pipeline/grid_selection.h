#pragma once
#include "pdf/pdf_deskew.h"
#include "pipeline/pdf_extract_tables.h"
#include "tables/table_structure.h"
#include <cstddef>
#include <optional>
#include <vector>

namespace parsing::debug {
struct GridTrace;
}

namespace parsing::process_pdf::detail {
enum class GridPolicy { full, try_light };
inline constexpr GridPolicy default_grid_policy = GridPolicy::try_light;
struct GridSelection {
    GridDecision decision;
    bool kept = false;
    bool adaptive = false;
    cv::Mat binary, mask;
    tables_to_json::Grid grid;
    line_detection::Result lines;
    std::optional<rotate_pdf::Rotation> transform;

    [[nodiscard]] size_t largest_group() const noexcept;
    // Shares pixels with gray or the cached rotation. Finish structure analysis
    // before OCR modifies those pixels and releases the mask.
    [[nodiscard]] cv::Mat aligned_source(const cv::Mat& gray);
    [[nodiscard]] std::vector<tables_to_json::Structure>&
    ensure_structure(const cv::Mat& gray, tables_to_json::GroupConfidence* groups = nullptr);

  private:
    cv::Mat aligned_;
    std::optional<std::vector<tables_to_json::Structure>> components_;
};

[[nodiscard]] GridSelection select_grid(const cv::Mat& gray, debug::GridTrace* trace = nullptr,
                                        GridPolicy policy = default_grid_policy);
} // namespace parsing::process_pdf::detail
