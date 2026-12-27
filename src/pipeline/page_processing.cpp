#include "pipeline/page_processing.h"
#include "pipeline/grid_selection.h"
#include "image/binarization.h"
#include "image/scan_correction.h"
#include "ocr/border_cleanup.h"
#include "ocr/cell_recognition.h"
#include "ocr/column_profile.h"
#include "pdf/coordinates.h"
#include "pdf/pdf_enhance_contrast.h"
#include "pdf/render.h"
#include "tables/borderless.h"
#include <algorithm>
#include <cmath>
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

cv::Mat DocumentReader::grayscale(int index, bool* unchanged_frame) {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto page = pdf::load_page(*document_, index);
    const pdf::Renderer renderer;
    auto rendered =
        renderer.render(*page, pdf::default_dpi, "Cannot render page " + std::to_string(index + 1));
    if (unchanged_frame) {
        const auto box = page->page_rect();
        const double scale = pdf::pixels_per_point(pdf::default_dpi);
        *unchanged_frame = page->orientation() == poppler::page::portrait && box.x() == 0 &&
                           box.y() == 0 && std::abs(box.width() * scale - rendered.width()) <= 1 &&
                           std::abs(box.height() * scale - rendered.height()) <= 1;
    }
    // Convert the borrowed BGR view before Poppler releases its buffer.
    cv::Mat gray;
    cv::cvtColor(pdf::pixel_view(rendered), gray, cv::COLOR_BGR2GRAY);
    return gray;
}

std::vector<tables_to_json::Word> DocumentReader::words(int index,
                                                        tables_to_json::WordFilterCounts* dropped) {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto page = pdf::load_page(*document_, index);
    return tables_to_json::page_words(*page, dropped);
}

namespace {
constexpr double pixels_per_point = pdf::pixels_per_point(pdf::default_dpi);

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

} // namespace

void attach_pdf_words(GridSelection& selection, std::vector<tables_to_json::Word> words,
                      tables_to_json::ExtractionStats& stats) {
    if (selection.transform) {
        for (auto& word : words) align_word(word, *selection.transform);
    }
    tables_to_json::assign_words(selection.grid, words, &stats);
}

namespace {
// Only the opt-in fallback may read words before finding cells. The reader uses
// the same document lock as for ruled pages. The detector moves each matched word
// into its physical cell; assigning again would also pick up unrelated text.
void try_borderless(DocumentReader& reader, int index, cv::Size2d extent, GridSelection& geometry,
                    tables_to_json::ExtractionStats& stats, PageMetrics* metrics) {
    tables_to_json::WordFilterCounts dropped;
    auto words = reader.words(index, &dropped);
    const auto evidence = assess_words(words, extent, dropped);
    if (metrics) metrics->text_layer.emplace().page = evidence;
    const auto count = words.size();
    stats.omitted_words = count;
    if (evidence.quality() != WordQuality::potentially_usable) return;
    auto grid = tables_to_json::experimental::borderless(std::move(words), {});
    if (grid.empty()) return;
    for (const auto& group : grid)
        for (const auto& cell : group) stats.omitted_words -= cell.words.size();
    if (metrics) metrics->mapped_words = count - stats.omitted_words;
    geometry.grid = std::move(grid);
    geometry.kept = true;
    geometry.decision.borderless = true;
}

// Coverage needs clean interiors even when no cell will go through OCR.
void erase_borders(GridSelection& geometry, cv::Mat& gray, PageMetrics* metrics,
                   debug::PageObserver* observer) {
    std::vector<cv::Rect> cells;
    for (const auto& group : geometry.grid)
        for (const auto& cell : group) cells.push_back(cell.interior);
    if (metrics) metrics->detected_cells = cells.size();
    const auto erase =
        text_layer_pdf::border_erase_mask(gray, geometry.mask, cells, pdf::default_dpi);
    if (observer) observer->borders_ready(gray, erase);
    geometry.mask.release();
    geometry.binary.setTo(255, erase);
    gray.setTo(255, erase);
}

void record_native_cells(const tables_to_json::Grid& grid, PageMetrics* metrics,
                         debug::CellTraces* traces) {
    if (!metrics && !traces) return;
    for (const auto& group : grid) {
        if (metrics) metrics->detected_cells += group.size();
        for (const auto& cell : group) {
            if (traces) {
                auto& trace = (*traces)[&cell];
                trace.outcome =
                    cell.words.empty() ? debug::Outcome::no_mapped_words : debug::Outcome::native;
                trace.mapped_words = cell.words.size();
                trace.native_text = tables_to_json::cell_text(cell.words);
            }
            if (!metrics) continue;
            if (cell.words.empty()) {
                ++metrics->no_mapped_words;
                continue;
            }
            ++metrics->native_cells;
            for (const auto& word : cell.words) {
                if (word.text.find("\xef\xbf\xbd") != std::string::npos) {
                    ++metrics->replacement_cells;
                    break;
                }
            }
        }
    }
}

// Apply the assessment once. Only unresolved tables need column evidence or OCR jobs.
bool route_table(std::vector<tables_to_json::GridCell>& group, const TableCoverage& table,
                 PageMetrics* metrics, debug::CellTraces* traces) {
    bool needs_ocr = false;
    for (size_t i = 0; i < group.size(); ++i) {
        auto& cell = group[i];
        const auto& decision = table.cells[i];
        auto* trace = traces ? &(*traces)[&cell] : nullptr;
        if (trace) {
            trace->coverage = decision;
            trace->mapped_words = cell.words.size();
            if (!cell.words.empty()) trace->native_text = tables_to_json::cell_text(cell.words);
        }
        if (decision.state == Coverage::reliable_native) {
            if (trace) trace->outcome = debug::Outcome::native;
            if (metrics) ++metrics->native_cells;
        } else if (decision.state == Coverage::confirmed_empty) {
            if (trace) trace->outcome = debug::Outcome::confirmed_empty;
            if (metrics) ++metrics->skipped_empty;
        } else {
            if (trace && !cell.words.empty()) {
                trace->native_rejected = true;
                trace->native_rejection_reason = decision.reason;
            }
            cell.words.clear();
            needs_ocr = true;
        }
    }
    return needs_ocr;
}

void read_cells(GridSelection& geometry, const cv::Mat& gray,
                const std::vector<TableCoverage>& coverage, text_layer_pdf::WorkerOcr& ocr,
                const scan_artifacts::Correction& correction,
                const std::vector<scan_artifacts::Band>& bands, PageMetrics* metrics,
                debug::CellTraces* traces) {
    constexpr int binary_ink_threshold = 225;
    auto& binary = geometry.binary;
    // Coarse rejection only. Correction uses inverse-mapped pixels in individual spans.
    std::vector<cv::Rect2d> aligned_bands;
    for (const auto& band : bands)
        aligned_bands.push_back(geometry.transform ? geometry.transform->bounds(band.bounds)
                                                   : cv::Rect2d(band.bounds));
    // The grid stays in place and map insertions keep profile addresses stable.
    std::map<std::pair<size_t, size_t>, text_layer_pdf::ColumnProfile> profiles;
    std::vector<text_layer_pdf::CellRegion> regions;
    for (const auto& table : coverage) {
        auto& group = geometry.grid[table.group];
        if (!route_table(group, table, metrics, traces)) continue;
        for (size_t i = 0; i < group.size(); ++i) {
            const auto state = table.cells[i].state;
            if (state == Coverage::confirmed_empty) continue;
            auto& cell = group[i];
            auto* trace = traces ? &traces->at(&cell) : nullptr;
            const auto& range = cell.range;
            auto* profile = range && range->rowspan == 1 && range->colspan == 1
                                ? &profiles[{table.group, range->column}]
                                : nullptr;
            if (state == Coverage::reliable_native) {
                if (profile)
                    profile->observe(trace ? trace->native_text
                                           : tables_to_json::cell_text(cell.words),
                                     range->row);
                continue;
            }
            const auto region = cell.interior & cv::Rect({}, gray.size());
            if (region.empty()) continue;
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
            // Do not reassign the clipped reading by overlap: a neighbouring cell
            // can share the same border pixels and already have verified words.
            regions.push_back({region, pale, &cell.ocr_bounds, profile, range ? range->row : 0,
                               trace, &cell.words});
            if (std::any_of(aligned_bands.begin(), aligned_bands.end(),
                            [&](const auto& box) { return !(box & cv::Rect2d(region)).empty(); }))
                regions.back().corrected = correction.apply(gray, region, geometry.transform);
        }
    }
    if (regions.empty()) return;
    text_layer_pdf::CellStats stats;
    (void)text_layer_pdf::recognize_cells(binary, gray, regions, ocr, pdf::default_dpi,
                                          metrics ? &stats : nullptr);
    if (metrics) {
        metrics->accepted_ocr_cells = stats.accepted_cells;
        metrics->recognized_pale_cells = stats.recognized_pale_cells;
        metrics->changed_retry_cells = stats.changed_retry_cells;
        metrics->ocr_calls = stats.calls;
        metrics->ocr_retries = stats.retries;
        metrics->retried_cells = stats.retried_cells;
        metrics->skipped_empty += regions.size() - (stats.calls - stats.retries);
    }
}
} // namespace

std::vector<tables_to_json::Table> export_cells(tables_to_json::Grid& grid,
                                                const debug::CellTraces& traces,
                                                debug::PageObserver* observer) {
    if (!observer) return tables_to_json::export_grid(std::move(grid));
    tables_to_json::ExportMap mapping;
    auto tables = tables_to_json::export_grid(grid, mapping);
    observer->cells_exported(grid, traces, mapping, tables);
    return tables;
}

PageResult process_page(DocumentReader& reader, int index, text_layer_pdf::WorkerOcr& ocr,
                        PageMetrics* metrics, debug::PageObserver* observer, const TextMode mode,
                        GridPolicy policy, Borderless borderless) {
    using Clock = std::chrono::steady_clock;
    const auto start = metrics ? Clock::now() : Clock::time_point{};
    // Do not charge drawing and PDF publication to extraction stages.
    auto* times = metrics && !observer ? &metrics->stage_ms : nullptr;
    auto previous = start;
    const auto lap = [&] {
        const auto now = Clock::now();
        const std::chrono::duration<double, std::milli> elapsed = now - previous;
        previous = now;
        return elapsed.count();
    };
    bool unchanged_frame = false;
    auto gray =
        reader.grayscale(index, borderless == Borderless::enabled ? &unchanged_frame : nullptr);
    if (times) times->render = lap();
    std::optional<debug::GridTrace> trace;
    auto geometry = select_grid(gray, observer ? &trace.emplace() : nullptr, policy);
    PageResult result;
    const bool fallback = !geometry.kept && unchanged_frame && !geometry.transform;
    const auto extent = cv::Size2d(gray.size()) / pixels_per_point;
    if (fallback) {
        if (times) times->grid = lap();
        try_borderless(reader, index, extent, geometry, result.stats, metrics);
    }
    const bool virtual_grid = geometry.decision.borderless;
    // Estimate on the original render, before alignment or border erasure. Only
    // tracing needs scan diagnostics on pages that cannot request OCR.
    std::vector<scan_artifacts::Band> bands;
    if (observer ||
        (mode == TextMode::automatic && !virtual_grid && geometry.kept && geometry.largest_group()))
        bands = scan_artifacts::detect(gray, pdf::default_dpi);
    const scan_artifacts::Correction correction(gray, bands, pdf::default_dpi);
    if (observer) {
        trace->artifacts = bands;
        trace->correction = &correction;
        trace->aligned = geometry.aligned_source(gray);
        auto& winner = geometry.adaptive ? *trace->adaptive : trace->fixed;
        if (!virtual_grid && geometry.largest_group())
            (void)geometry.ensure_structure(gray, &winner.confidence);
        observer->grid_selected(index, gray, *trace, geometry);
        trace.reset();
    }
    result.kept = geometry.kept;
    if (metrics) {
        metrics->text_mode = mode;
        metrics->grid_decision = geometry.decision;
        if (geometry.kept && !virtual_grid)
            metrics->components = std::move(geometry.ensure_structure(gray));
        metrics->adaptive = geometry.adaptive;
    }
    if (times && !fallback) times->grid = lap();
    if (times && fallback && !virtual_grid) times->words = lap();
    // A selected frame can have contour groups but no reconstructible cells.
    if (geometry.kept && geometry.largest_group() != 0) {
        if (!virtual_grid) {
            tables_to_json::WordFilterCounts dropped;
            auto words = reader.words(index, metrics ? &dropped : nullptr);
            if (metrics) {
                metrics->text_layer.emplace().page = assess_words(words, extent, dropped);
                metrics->mapped_words = words.size();
            }
            attach_pdf_words(geometry, std::move(words), result.stats);
            if (metrics) metrics->mapped_words -= result.stats.omitted_words;
        }
        if (metrics) {
            metrics->text_layer->assigned = assess_assigned_words(
                geometry.grid,
                virtual_grid ? extent : cv::Size2d(geometry.binary.size()) / pixels_per_point);
        }
        debug::CellTraces traces;
        if (virtual_grid || mode == TextMode::native) {
            record_native_cells(geometry.grid, metrics, observer ? &traces : nullptr);
            if (times) times->words = lap();
        } else {
            if (times) times->words = lap();
            gray = geometry.aligned_source(gray);
            erase_borders(geometry, gray, metrics, observer);
            auto coverage = assess_tables(geometry, gray);
            if (times) times->coverage = lap();
            read_cells(geometry, gray, coverage, ocr, correction, bands, metrics,
                       observer ? &traces : nullptr);
            if (metrics) metrics->coverage = std::move(coverage);
            if (times) times->reading = lap();
            if (observer) observer->cells_read(geometry.binary, geometry.grid, traces);
        }
        result.tables = export_cells(geometry.grid, traces, observer);
        if (times) times->export_cells = lap();
    }
    if (metrics) {
        metrics->milliseconds =
            std::chrono::duration<double, std::milli>(Clock::now() - start).count();
        if (observer) observer->page_finished(result, *metrics);
    }
    return result;
}
} // namespace parsing::process_pdf::detail
