#include "pipeline/grid_selection.h"
#include "image/binarization.h"
#include "pdf/coordinates.h"
#include "pdf/pdf_denoise.h"
#include "pdf/pdf_enhance_contrast.h"
#include "tables/pdf_filter_table_pages.h"
#include <opencv2/imgproc.hpp>
#include <algorithm>
#include <utility>

namespace parsing::process_pdf::detail {
size_t GridSelection::largest_group() const noexcept {
    size_t count = 0;
    for (const auto& group : grid) count = std::max(count, group.size());
    return count;
}

cv::Mat GridSelection::aligned_source(const cv::Mat& gray) {
    if (!transform) return gray;
    if (aligned_.empty()) aligned_ = transform->apply(gray);
    return aligned_;
}

std::vector<tables_to_json::Structure>& GridSelection::ensure_structure(const cv::Mat& gray) {
    if (!components_) {
        components_ = tables_to_json::analyze_structure(grid, lines, mask, aligned_source(gray),
                                                        pdf::default_dpi);
    }
    return *components_;
}

namespace {
GridSelection detect_grid(const cv::Mat& gray, int adaptive_window_px = 0) {
    constexpr int geometry_mean_offset = 14;
    GridSelection result;
    cv::Mat image;
    if (adaptive_window_px)
        cv::adaptiveThreshold(gray, image, 255, cv::ADAPTIVE_THRESH_MEAN_C, cv::THRESH_BINARY,
                              adaptive_window_px, geometry_mean_offset);
    else
        cv::compare(gray, contrast_pdf::default_threshold, image, cv::CMP_GE);
    denoise_pdf::remove_noise_in_place(image);
    if (const auto alignment = rotate_pdf::find_table_alignment(image)) {
        result.transform = rotate_pdf::rotation(image.size(), alignment->angle);
        image = result.transform->apply(image);
    }
    auto lines = line_detection::detect(
        image, line_detection::Options::at_least(detect_tables_pdf::minimum_fraction));
    auto mask = line_detection::rasterize(lines, image.size());
    const bool selected = detect_tables_pdf::has_table_mask(mask);
    if (!selected) {
        // Two adjacent cells need at least five rules. Bound work on noisy pages.
        constexpr int max_repair_segments = 512;
        constexpr int min_rules_per_axis = 2;
        constexpr int min_rules_for_pair = 5;
        if (lines.segments.size() > max_repair_segments) return result;
        int horizontal = 0, vertical = 0;
        for (const auto& line : lines.segments)
            if (line.angle == 0) ++(line.horizontal ? horizontal : vertical);
        if (std::min(horizontal, vertical) < min_rules_per_axis ||
            horizontal + vertical < min_rules_for_pair)
            return result;
    }
    result.grid = tables_to_json::reconstruct_grid(image, lines, mask, pdf::default_dpi);
    constexpr int min_repaired_cells = 2;
    if (!selected &&
        (result.largest_group() < min_repaired_cells || !detect_tables_pdf::has_table_mask(mask)))
        return {};
    result.lines = std::move(lines);
    result.kept = true;
    result.mask = std::move(mask);
    result.adaptive = adaptive_window_px != 0;
    result.binary = std::move(image);
    return result;
}

bool has_strong_component(const std::vector<tables_to_json::Structure>& components) {
    return std::any_of(components.begin(), components.end(), [](const auto& c) {
        return c.confidence == tables_to_json::Confidence::strong;
    });
}
} // namespace

GridSelection select_grid(const cv::Mat& gray) {
    auto fixed = detect_grid(gray);
    const int window = binarization::geometry_window(gray, pdf::default_dpi);
    if (!window) return fixed;

    auto local = detect_grid(gray, window);
    const auto count = local.largest_group();
    // Never promote a lone adaptive frame. Only multi-cell ties need structure.
    if (count <= 1) return fixed;
    const auto fixed_count = fixed.largest_group();
    if (count > fixed_count) return local;
    if (count == fixed_count && !has_strong_component(fixed.ensure_structure(gray)) &&
        has_strong_component(local.ensure_structure(gray)))
        return local;
    return fixed;
}
} // namespace parsing::process_pdf::detail
