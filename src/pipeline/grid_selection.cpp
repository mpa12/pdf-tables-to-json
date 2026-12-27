#include "pipeline/grid_selection.h"
#include "debug/page_trace.h"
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

std::vector<tables_to_json::Structure>&
GridSelection::ensure_structure(const cv::Mat& gray, tables_to_json::GroupConfidence* groups) {
    if (!components_) {
        components_ = tables_to_json::analyze_structure(grid, lines, mask, aligned_source(gray),
                                                        pdf::default_dpi, groups);
    }
    return *components_;
}

namespace {
enum class Preparation { full, light };
GridSelection detect_grid(const cv::Mat& gray, int adaptive_window_px, debug::CandidateTrace* trace,
                          Preparation preparation = Preparation::full) {
    constexpr int geometry_mean_offset = 14;
    GridSelection result;
    cv::Mat image;
    if (adaptive_window_px)
        cv::adaptiveThreshold(gray, image, 255, cv::ADAPTIVE_THRESH_MEAN_C, cv::THRESH_BINARY,
                              adaptive_window_px, geometry_mean_offset);
    else
        cv::compare(gray, contrast_pdf::default_threshold, image, cv::CMP_GE);
    // The light candidate uses the fixed pixels unchanged. The observer sees these
    // views only until grid_selected returns, before any border cleanup.
    if (preparation == Preparation::light) {
        if (trace) trace->binary = trace->denoised = image;
    } else {
        if (trace) trace->binary = image.clone();
        denoise_pdf::remove_noise_in_place(image);
        if (trace) trace->denoised = image;
        if (const auto alignment = rotate_pdf::find_table_alignment(image)) {
            result.transform = rotate_pdf::rotation(image.size(), alignment->angle);
            image = result.transform->apply(image);
            if (trace) trace->angle = alignment->angle;
        }
    }
    if (trace) trace->deskew = image;
    auto lines = line_detection::detect(
        image, line_detection::Options::at_least(detect_tables_pdf::minimum_fraction));
    auto mask = line_detection::rasterize(lines, image.size());
    if (trace) {
        trace->lines = lines;
        trace->before = mask;
    }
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
    if (trace) mask = mask.clone(); // Preserve the original pixels across in-place repair.
    result.grid = tables_to_json::reconstruct_grid(image, lines, mask, pdf::default_dpi);
    if (trace) trace->after = mask;
    constexpr int min_repaired_cells = 2;
    if (!selected &&
        (result.largest_group() < min_repaired_cells || !detect_tables_pdf::has_table_mask(mask))) {
        // Keep the transform even without tracing: a rejected deskewed page is not
        // eligible for native-only detection in the original frame.
        result.grid.clear();
        return result;
    }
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

// Look for complete rectangular regions in the source, independently of the
// repaired line mask. A broken border, slight tilt or attached stroke changes
// the area of its outline or one of its holes. Ignore only compact glyphs.
struct InkGrid {
    size_t tables = 0;
    std::vector<cv::Rect> cells;
};

// A noisy or shaded page can have a very large number of contours. Check
// samples before allocating any, including pale backgrounds above cutoff.
bool clean_paper(const cv::Mat& gray) {
    constexpr int stride = 5;
    size_t samples = 0, marked = 0, gray_pixels = 0;
    for (int y = 0; y < gray.rows; y += stride) {
        const auto* row = gray.ptr<uchar>(y);
        for (int x = 0; x < gray.cols; x += stride) {
            ++samples;
            marked += row[x] != 255;
            gray_pixels += row[x] != 255 && row[x] >= contrast_pdf::default_threshold;
        }
    }
    return marked <= samples / 5 && gray_pixels <= samples / 50;
}

std::string_view inspect_ink(const cv::Mat& gray, int cutoff, InkGrid& ink) {
    const cv::Mat foreground = gray < cutoff;
    std::vector<std::vector<cv::Point>> contours;
    std::vector<cv::Vec4i> hierarchy;
    cv::findContours(foreground, contours, hierarchy, cv::RETR_CCOMP, cv::CHAIN_APPROX_SIMPLE);
    constexpr int glyph_limit = pdf::default_dpi / 4;
    constexpr int corner_allowance = 16; // Area in pixels, independent of rule length.
    for (size_t i = 0; i < contours.size(); ++i) {
        if (hierarchy[i][3] >= 0) continue;
        const auto box = cv::boundingRect(contours[i]);
        const int length = std::max(box.width, box.height);
        const int width = std::min(box.width, box.height);
        if (length < glyph_limit) {
            if (cutoff == contrast_pdf::default_threshold &&
                cv::contourArea(contours[i]) <= denoise_pdf::default_max_area)
                return "smallMarks";
            if (length >= 20 && length > 8 * width) return "looseRule";
            // On a short page even a glyph stem can qualify as a vertical line.
            // Avoid running detection twice when we cannot rule that out here.
            if (box.height >= detect_tables_pdf::minimum_fraction * gray.rows) return "tallMark";
            continue;
        }
        if (width < glyph_limit || hierarchy[i][2] < 0) return "looseRule";
        const auto rectangular = [&](size_t k, const cv::Rect& r) {
            return (r.width - 1) * (r.height - 1) - cv::contourArea(contours[k]) <=
                   corner_allowance;
        };
        if (!rectangular(i, box)) return "irregularOutline";
        const auto start = ink.cells.size();
        for (int j = hierarchy[i][2]; j >= 0; j = hierarchy[j][0]) {
            const auto cell = cv::boundingRect(contours[j]);
            if (!rectangular(j, cell)) return "irregularCell";
            // Avoid the small enclosed holes where denoising has a separate policy.
            if (std::max(cell.width, cell.height) <= 80) return "smallCell";
            ink.cells.push_back(cell);
            if (ink.cells.size() > 512) return "denseGrid";
        }
        if (ink.cells.size() - start < 2) return "partialGrid";
        ++ink.tables;
    }
    return ink.tables ? "" : "noClearGrid";
}

// Check locations, not just totals: a spurious split cannot compensate for a
// missing cell elsewhere. The source probe bounds this search to 512 cells.
bool take_cell(InkGrid& ink, const cv::Rect& cell) {
    const auto match = std::find_if(ink.cells.begin(), ink.cells.end(), [&](const auto& source) {
        return cv::norm(source.tl() - cell.tl()) <= 2 && cv::norm(source.br() - cell.br()) <= 2;
    });
    if (match == ink.cells.end()) return false;
    *match = ink.cells.back();
    ink.cells.pop_back();
    return true;
}

std::string_view check_structure(GridSelection& candidate, const cv::Mat& gray, InkGrid& dark,
                                 InkGrid& pale, tables_to_json::GroupConfidence& groups) {
    if (!candidate.kept || candidate.largest_group() < 2) return "noCells";
    for (const auto& line : candidate.lines.segments) {
        if (line.angle != 0) return "inclinedLine";
    }
    const auto& components = candidate.ensure_structure(gray, &groups);
    size_t tables = 0;
    for (size_t i = 0; i < candidate.grid.size(); ++i) {
        const auto& group = candidate.grid[i];
        if (group.empty()) continue;
        if (group.size() < 2 || groups[i] != tables_to_json::Confidence::strong) return "weakGroup";
        for (const auto& cell : group) {
            if (!cell.range || !take_cell(dark, cell.interior) || !take_cell(pale, cell.interior))
                return "partialGrid";
        }
        ++tables;
    }
    if (tables != dark.tables || !dark.cells.empty()) return "incompleteGrid";
    for (const auto& c : components) {
        if (!c.cells || c.ends || c.open_fraction || c.support < 1 || c.margin <= 0)
            return "unsupportedGrid";
    }
    return {};
}

GridSelection full_grid(const cv::Mat& gray, int window, debug::GridTrace* trace) {
    auto fixed = detect_grid(gray, 0, trace ? &trace->fixed : nullptr);
    if (!window) return fixed;

    auto local = detect_grid(gray, window, trace ? &trace->adaptive.emplace() : nullptr);
    const auto count = local.largest_group();
    // Never promote a lone adaptive frame. Only multi-cell ties need structure.
    if (count <= 1) return fixed;
    const auto fixed_count = fixed.largest_group();
    if (count > fixed_count) return local;
    if (count == fixed_count &&
        !has_strong_component(
            fixed.ensure_structure(gray, trace ? &trace->fixed.confidence : nullptr)) &&
        has_strong_component(
            local.ensure_structure(gray, trace ? &trace->adaptive->confidence : nullptr)))
        return local;
    return fixed;
}
} // namespace

GridSelection select_grid(const cv::Mat& gray, debug::GridTrace* trace, GridPolicy policy) {
    // Never bypass an adaptive comparison. Probe the original pixels just once.
    const int window = binarization::geometry_window(gray, pdf::default_dpi);
    if (policy == GridPolicy::full) return full_grid(gray, window, trace);
    InkGrid dark, pale;
    std::string_view reason;
    if (window)
        reason = "adaptiveEvidence";
    else if (!clean_paper(gray))
        reason = "background";
    else
        reason = inspect_ink(gray, contrast_pdf::default_threshold, dark);
    if (reason.empty()) {
        reason = inspect_ink(gray, 256 - binarization::rule_contrast, pale);
        if (reason.empty() &&
            (pale.tables != dark.tables || pale.cells.size() != dark.cells.size()))
            reason = "paleRules";
    }
    if (reason.empty()) {
        debug::CandidateTrace snapshot;
        auto candidate = detect_grid(gray, 0, trace ? &snapshot : nullptr, Preparation::light);
        reason = check_structure(candidate, gray, dark, pale, snapshot.confidence);
        if (reason.empty()) {
            candidate.decision.lightweight = true;
            if (trace) trace->fixed = std::move(snapshot);
            return candidate;
        }
    }
    auto selected = full_grid(gray, window, trace);
    selected.decision.fallback = reason;
    return selected;
}
} // namespace parsing::process_pdf::detail
