#include "pipeline/page_processing.h"
#include "debug/page_trace.h"
#include "pipeline/grid_selection.h"
#include "image/binarization.h"
#include "ocr/border_cleanup.h"
#include "ocr/cell_recognition.h"
#include "ocr/column_profile.h"
#include "pdf/coordinates.h"
#include "pdf/pdf_enhance_contrast.h"
#include "pdf/render.h"
#include <opencv2/imgproc.hpp>
#include <chrono>
#include <map>
#include <string>
#include <utility>

namespace parsing::process_pdf::detail {
DocumentReader::DocumentReader(const fs::path& input) : document_(pdf::open_document(input)) {
    pdf::require_rendering();
}

int DocumentReader::page_count() {
    std::lock_guard<std::mutex> lock(mutex_);
    return document_->pages();
}

cv::Mat DocumentReader::grayscale(int index) {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto page = pdf::load_page(*document_, index);
    const pdf::Renderer renderer;
    auto rendered =
        renderer.render(*page, pdf::default_dpi, "Cannot render page " + std::to_string(index + 1));
    // Convert the borrowed BGR view before Poppler releases its buffer.
    cv::Mat gray;
    cv::cvtColor(pdf::pixel_view(rendered), gray, cv::COLOR_BGR2GRAY);
    return gray;
}

std::vector<tables_to_json::Word> DocumentReader::words(int index) {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto page = pdf::load_page(*document_, index);
    return tables_to_json::page_words(*page);
}

namespace {
constexpr double pixels_per_point = pdf::pixels_per_point(pdf::default_dpi);

cv::Rect pixels(const cv::Rect2d& box) {
    return {cvRound(box.x * pixels_per_point), cvRound(box.y * pixels_per_point),
            cvRound(box.width * pixels_per_point), cvRound(box.height * pixels_per_point)};
}

// Rotate unrounded PDF edges in the same pixel frame as the selected grid.
void align_word(tables_to_json::Word& word, const rotate_pdf::Rotation& transform) {
    const auto box = transform.bounds({word.left * pixels_per_point, word.top * pixels_per_point,
                                       (word.right - word.left) * pixels_per_point,
                                       (word.bottom - word.top) * pixels_per_point});
    word.left = box.x / pixels_per_point;
    word.top = box.y / pixels_per_point;
    word.right = (box.x + box.width) / pixels_per_point;
    word.bottom = (box.y + box.height) / pixels_per_point;
}

// Even a small amount of uncovered ink may be a minus before a long number.
bool has_detached_sign(const cv::Mat& uncovered, const cv::Rect& text) {
    constexpr double min_width_in_text_heights = 0.15;
    constexpr int min_aspect_ratio = 2;
    if (text.x <= 0) return false;
    const auto left = uncovered(cv::Rect(0, text.y, text.x, text.height));
    std::vector<std::vector<cv::Point>> contours;
    cv::findContours(left, contours, cv::RETR_EXTERNAL, cv::CHAIN_APPROX_SIMPLE);
    for (const auto& contour : contours) {
        const auto mark = cv::boundingRect(contour);
        if (mark.width >= min_width_in_text_heights * text.height &&
            mark.width >= min_aspect_ratio * mark.height && mark.br().x < text.x &&
            text.x - mark.br().x < text.height)
            return true;
    }
    return false;
}
} // namespace

bool native_text_covers_ink(const tables_to_json::GridCell& cell, const cv::Rect& region,
                            const cv::Mat& gray, debug::CellTrace* trace) {
    const auto reject = [trace](const char* reason) {
        if (trace) {
            trace->native_rejected = true;
            trace->native_rejection_reason = reason;
        }
        return false;
    };
    constexpr int ink_threshold = 225;
    constexpr double max_word_to_cell_ratio = 2.0;
    constexpr double min_inside_fraction = 0.9;
    constexpr double max_overlap_fraction = 0.5;
    constexpr double max_missing_ink_fraction = 0.05;
    if (cell.words.empty()) return false;
    cv::Mat ink = gray(region) < ink_threshold;
    const int total = cv::countNonZero(ink);
    if (!total) return reject("noInk");
    cv::Mat covered = cv::Mat::zeros(region.size(), CV_8U);
    cv::Rect text;
    for (const auto& word : cell.words) {
        if (word.text.find("\xef\xbf\xbd") != std::string::npos)
            return reject("replacementCharacter");
        const auto box =
            pixels({word.left, word.top, word.right - word.left, word.bottom - word.top});
        if (box.empty() || box.width > max_word_to_cell_ratio * region.width ||
            box.height > max_word_to_cell_ratio * region.height)
            return reject("invalidBox");
        const auto local = (box & region) - region.tl();
        if (local.empty() || local.area() < min_inside_fraction * box.width * box.height)
            return reject("outsideCell");
        if (!cv::countNonZero(ink(local))) return reject("wordWithoutInk");
        if (cv::countNonZero(covered(local)) > max_overlap_fraction * local.area())
            return reject("overlappingWords");
        text |= local;
        covered(local).setTo(255);
    }
    ink.setTo(0, covered);
    const int missing = cv::countNonZero(ink);
    if (!missing) return true;
    if (missing > max_missing_ink_fraction * total) return reject("uncoveredInk");
    if (has_detached_sign(ink, text)) return reject("detachedSign");
    return true;
}

namespace {
// Border erasure modifies both aligned images before OCR takes any cell views.
std::vector<tables_to_json::Table> read_cells(GridSelection& geometry, cv::Mat& gray,
                                              text_layer_pdf::WorkerOcr& ocr, PageMetrics* metrics,
                                              debug::PageObserver* observer) {
    constexpr int binary_ink_threshold = 225;
    auto& grid = geometry.grid;
    auto& binary = geometry.binary;
    {
        std::vector<cv::Rect> cells;
        for (const auto& group : grid)
            for (const auto& cell : group) cells.push_back(cell.interior);
        if (metrics) metrics->detected_cells = cells.size();
        const auto erase =
            text_layer_pdf::border_erase_mask(gray, geometry.mask, cells, pdf::default_dpi);
        if (observer) observer->borders_ready(gray, erase);
        geometry.mask.release();
        binary.setTo(255, erase);
        gray.setTo(255, erase);
    }
    // The grid stays in place and map insertions keep profile addresses stable.
    std::vector<std::map<size_t, text_layer_pdf::ColumnProfile>> profiles(grid.size());
    std::vector<text_layer_pdf::CellRegion> regions;
    debug::CellTraces traces;
    for (size_t table = 0; table < grid.size(); ++table) {
        for (auto& cell : grid[table]) {
            auto* trace = observer ? &traces[&cell] : nullptr;
            const auto region = cell.interior & cv::Rect({}, gray.size());
            if (region.empty()) continue;
            const auto& range = cell.range;
            auto* profile = range && range->rowspan == 1 && range->colspan == 1
                                ? &profiles[table][range->column]
                                : nullptr;
            if (native_text_covers_ink(cell, region, geometry.adaptive ? binary : gray, trace)) {
                if (trace) {
                    trace->outcome = debug::Outcome::native;
                    trace->native_text = tables_to_json::cell_text(cell.words);
                }
                if (profile)
                    profile->observe(trace ? trace->native_text
                                           : tables_to_json::cell_text(cell.words),
                                     range->row);
                if (metrics) ++metrics->native_cells;
                continue;
            }
            cell.words.clear();
            auto target = binary(region); // Writable ROI in the first-pass page.
            bool pale = !cv::countNonZero(target < binary_ink_threshold);
            if (pale) {
                if (!binarization::recover_text(gray(region), target, pdf::default_dpi)) {
                    if (trace) trace->outcome = debug::Outcome::recovery_failed;
                    if (metrics) ++metrics->skipped_empty;
                    continue;
                }
                if (trace) trace->recovered = true;
                if (metrics) ++metrics->recovered_pale_cells;
            } else if (geometry.adaptive) {
                binarization::prepare_text(gray(region), target, pdf::default_dpi);
                pale = !cv::countNonZero(gray(region) < contrast_pdf::default_threshold);
            }
            if (trace) trace->pale = pale;
            regions.push_back(
                {region, pale, &cell.ocr_bounds, profile, range ? range->row : 0, trace});
        }
    }
    if (!regions.empty()) {
        text_layer_pdf::CellStats stats;
        const auto words = text_layer_pdf::recognize_cells(
            binary, gray, regions, ocr, pdf::default_dpi, metrics ? &stats : nullptr);
        if (metrics) {
            metrics->recognized_pale_cells = stats.recognized_pale_cells;
            metrics->changed_retry_cells = stats.changed_retry_cells;
            metrics->ocr_calls = stats.calls;
            metrics->ocr_retries = stats.retries;
            metrics->retried_cells = stats.retried_cells;
            metrics->skipped_empty += regions.size() - (stats.calls - stats.retries);
        }
        tables_to_json::assign_words(grid, words);
    }
    if (!observer) return tables_to_json::export_grid(std::move(grid));
    observer->cells_read(binary, grid, traces);
    tables_to_json::ExportMap mapping;
    auto tables = tables_to_json::export_grid(grid, mapping);
    observer->cells_exported(grid, traces, mapping, tables);
    return tables;
}

} // namespace

PageResult process_page(DocumentReader& reader, int index, text_layer_pdf::WorkerOcr& ocr,
                        PageMetrics* metrics, debug::PageObserver* observer) {
    using Clock = std::chrono::steady_clock;
    const auto start = metrics ? Clock::now() : Clock::time_point{};
    auto gray = reader.grayscale(index);
    auto geometry = [&] {
        if (!observer) return select_grid(gray);
        debug::GridTrace trace;
        auto selected = select_grid(gray, &trace);
        trace.aligned = selected.aligned_source(gray);
        auto& winner = selected.adaptive ? *trace.adaptive : trace.fixed;
        if (selected.largest_group()) (void)selected.ensure_structure(gray, &winner.confidence);
        observer->grid_selected(index, gray, trace, selected);
        return selected;
    }();
    PageResult result;
    result.kept = geometry.kept;
    if (metrics && geometry.kept) {
        metrics->components = std::move(geometry.ensure_structure(gray));
        metrics->adaptive = geometry.adaptive;
    }
    // A selected frame can have contour groups but no reconstructible cells.
    if (geometry.kept && geometry.largest_group() != 0) {
        auto native = reader.words(index);
        gray = geometry.aligned_source(gray);
        if (geometry.transform) {
            for (auto& word : native) align_word(word, *geometry.transform);
        }
        tables_to_json::assign_words(geometry.grid, native, &result.stats);
        result.tables = read_cells(geometry, gray, ocr, metrics, observer);
    }
    if (metrics)
        metrics->milliseconds =
            std::chrono::duration<double, std::milli>(Clock::now() - start).count();
    return result;
}
} // namespace parsing::process_pdf::detail
