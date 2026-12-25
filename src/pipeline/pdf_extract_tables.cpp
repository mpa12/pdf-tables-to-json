#include "pdf/render.h"
#include "pipeline/pdf_extract_tables.h"
#include "pdf/pdf_enhance_contrast.h"
#include "image/binarization.h"
#include "pdf/pdf_denoise.h"
#include "pdf/pdf_deskew.h"
#include "tables/pdf_filter_table_pages.h"
#include "tables/pdf_extract_tables_from_text_layer.h"
#include "ocr/pdf_add_text_layer.h"
#include "ocr/column_profile.h"
#include <atomic>
#include <chrono>
#include <future>
#include <mutex>

namespace parsing::process_pdf {
namespace {
constexpr double pixels_per_point = contrast_pdf::dpi / 72.0;

cv::Rect pixels(const cv::Rect2d& box) {
    return {cvRound(box.x * pixels_per_point), cvRound(box.y * pixels_per_point),
            cvRound(box.width * pixels_per_point), cvRound(box.height * pixels_per_point)};
}

// A mixed PDF may contain a searchable header over a scanned body. Only trust
// native words where they cover the visible ink of this particular cell.
bool covers_text(const tables_to_json::GridCell& cell, const cv::Rect& region,
                 const cv::Mat& gray) {
    if (cell.words.empty()) return false;
    cv::Mat ink = gray(region) < 225;
    const int total = cv::countNonZero(ink);
    if (!total) return false;
    cv::Mat covered = cv::Mat::zeros(region.size(), CV_8U);
    cv::Rect text;
    for (const auto& word : cell.words) {
        if (word.text.find("\xef\xbf\xbd") != std::string::npos) return false;
        auto box = pixels({word.left, word.top, word.right - word.left, word.bottom - word.top});
        if (box.empty() || box.width > 2.0 * region.width || box.height > 2.0 * region.height)
            return false;
        const auto local = (box & region) - region.tl();
        if (local.empty() || local.area() < 0.9 * box.width * box.height ||
            !cv::countNonZero(ink(local)) || cv::countNonZero(covered(local)) > 0.5 * local.area())
            return false;
        text |= local;
        covered(local).setTo(255);
    }
    ink.setTo(0, covered);
    const int missing = cv::countNonZero(ink);
    if (!missing || missing > 0.05 * total) return !missing;
    // A detached sign can account for very little ink in a long number.
    if (text.x > 0) {
        const auto left = ink(cv::Rect(0, text.y, text.x, text.height));
        std::vector<std::vector<cv::Point>> contours;
        cv::findContours(left, contours, cv::RETR_EXTERNAL, cv::CHAIN_APPROX_SIMPLE);
        for (const auto& contour : contours) {
            const auto mark = cv::boundingRect(contour);
            if (mark.width >= 0.15 * text.height && mark.width >= 2 * mark.height &&
                mark.br().x < text.x && text.x - mark.br().x < text.height)
                return false;
        }
    }
    return true;
}

struct Geometry {
    cv::Mat binary, mask;
    tables_to_json::Grid grid;
    line_detection::Result lines;
    std::vector<tables_to_json::Structure> components;
    std::optional<rotate_pdf::Rotation> transform;
    cv::Mat aligned;

    cv::Mat source(const cv::Mat& gray) {
        if (!transform) return gray;
        if (aligned.empty()) aligned = transform->apply(gray);
        return aligned;
    }
    bool kept = false;
    bool adaptive = false;

    size_t largest_group() const {
        size_t count = 0;
        for (const auto& group : grid) count = std::max(count, group.size());
        return count;
    }
};

Geometry detect_grid(const cv::Mat& gray, int window) {
    Geometry result;
    cv::Mat image;
    if (window)
        cv::adaptiveThreshold(gray, image, 255, cv::ADAPTIVE_THRESH_MEAN_C, cv::THRESH_BINARY,
                              window, 14);
    else
        cv::compare(gray, contrast_pdf::default_threshold, image, cv::CMP_GE);
    denoise_pdf::remove_noise_in_place(image);
    if (const auto alignment = rotate_pdf::find_table_alignment(image)) {
        result.transform = rotate_pdf::rotation(image.size(), alignment->angle);
        image = result.transform->apply(image);
    }
    auto lines = line_detection::detect(image, {detect_tables_pdf::minimum_fraction, true});
    auto mask = line_detection::rasterize(lines, image.size());
    const bool selected = detect_tables_pdf::has_table_mask(mask);
    if (!selected) {
        // Two adjacent cells need at least five rules. Bound work on noisy pages.
        if (lines.segments.size() > 512) return result;
        int horizontal = 0, vertical = 0;
        for (const auto& line : lines.segments)
            if (line.angle == 0) ++(line.horizontal ? horizontal : vertical);
        if (std::min(horizontal, vertical) < 2 || horizontal + vertical < 5) return result;
    }
    result.grid = tables_to_json::reconstruct_grid(image, lines, mask, contrast_pdf::dpi);
    if (!selected && (result.largest_group() < 2 || !detect_tables_pdf::has_table_mask(mask)))
        return {};
    result.lines = std::move(lines);
    result.kept = true;
    result.mask = std::move(mask);
    result.adaptive = window != 0;
    result.binary = std::move(image);
    return result;
}

bool strong_grid(Geometry& geometry, const cv::Mat& gray) {
    if (!geometry.kept) return false;
    const auto source = geometry.source(gray);
    geometry.components = tables_to_json::analyze_structure(
        geometry.grid, geometry.lines, geometry.mask, source, contrast_pdf::dpi);
    return std::any_of(geometry.components.begin(), geometry.components.end(), [](const auto& c) {
        return c.confidence == tables_to_json::Confidence::strong;
    });
}

Geometry select_grid(const cv::Mat& gray, bool diagnostics) {
    auto fixed = detect_grid(gray, 0);
    const int window = binarization::geometry_window(gray, contrast_pdf::dpi);
    if (window) {
        auto local = detect_grid(gray, window);
        const auto count = local.largest_group();
        if (count > std::max<size_t>(1, fixed.largest_group())) {
            if (diagnostics) strong_grid(local, gray);
            return local;
        }
        // Break only multi-cell ties. Never drop a page or promote a lone frame.
        if (count > 1 && count == fixed.largest_group()) {
            if (!strong_grid(fixed, gray) && strong_grid(local, gray)) return local;
            return fixed;
        }
    }
    if (diagnostics) strong_grid(fixed, gray);
    return fixed;
}

void read_cells(Geometry& geometry, cv::Mat gray, std::unique_ptr<tesseract::TessBaseAPI>& ocr,
                PageMetrics* metrics) {
    auto& grid = geometry.grid;
    auto& binary = geometry.binary;
    {
        std::vector<cv::Rect> cells;
        for (const auto& group : grid)
            for (const auto& cell : group) cells.push_back(cell.interior);
        if (cells.empty()) return;
        const auto erase =
            text_layer_pdf::border_erase_mask(gray, geometry.mask, cells, contrast_pdf::dpi);
        geometry.mask.release();
        binary.setTo(255, erase);
        gray.setTo(255, erase);
    }
    std::vector<text_layer_pdf::CellRegion> regions;
    std::vector<std::map<size_t, text_layer_pdf::ColumnProfile>> profiles(grid.size());
    for (size_t table = 0; table < grid.size(); ++table) {
        for (auto& cell : grid[table]) {
            const auto region = cell.interior & cv::Rect({}, gray.size());
            if (region.empty()) continue;
            const auto& range = cell.range;
            auto* profile = range && range->rowspan == 1 && range->colspan == 1
                                ? &profiles[table][range->column]
                                : nullptr;
            if (covers_text(cell, region, geometry.adaptive ? binary : gray)) {
                if (profile) profile->observe(tables_to_json::cell_text(cell.words), range->row);
                if (metrics) ++metrics->native_cells;
                continue;
            }
            cell.words.clear();
            bool pale = !cv::countNonZero(binary(region) < 225);
            if (pale) {
                if (!binarization::recover_text(gray(region), binary(region), contrast_pdf::dpi)) {
                    if (metrics) ++metrics->skipped_empty;
                    continue;
                }
            } else if (geometry.adaptive) {
                binarization::prepare_text(gray(region), binary(region), contrast_pdf::dpi);
                pale = !cv::countNonZero(gray(region) < contrast_pdf::default_threshold);
            }
            regions.push_back({region, pale, &cell.ocr_bounds, profile, range ? range->row : 0});
        }
    }
    if (regions.empty()) return;
    if (!ocr) {
        ocr = std::make_unique<tesseract::TessBaseAPI>();
        if (ocr->Init(nullptr, "rus+eng", tesseract::OEM_LSTM_ONLY) != 0)
            throw std::runtime_error("Cannot initialize OCR languages: rus+eng");
    }
    text_layer_pdf::CellStats stats;
    const auto words =
        text_layer_pdf::recognize_cells(binary, gray, regions, *ocr, contrast_pdf::dpi, stats);
    if (metrics) {
        metrics->ocr_calls = stats.calls;
        metrics->ocr_retries = stats.retries;
        metrics->retried_cells = stats.retried_cells;
        metrics->skipped_empty += regions.size() - (stats.calls - stats.retries);
    }
    tables_to_json::assign_words(grid, words);
}

ProcessingResult run(const fs::path& input, size_t workers, std::vector<PageMetrics>* pages) {
    if (!fs::is_regular_file(input))
        throw std::runtime_error("Pass a path to an existing PDF file.");
    if (workers < 1 || workers > 32)
        throw std::runtime_error("Worker count must be between 1 and 32.");
    std::unique_ptr<poppler::document> document(poppler::document::load_from_file(input.string()));
    if (!document || document->is_locked() || document->pages() == 0)
        throw std::runtime_error("Cannot open PDF: invalid, empty, or password protected.");
    if (!poppler::page_renderer::can_render())
        throw std::runtime_error("Poppler rendering support is unavailable.");
    const int count = document->pages();
    std::vector<PageResult> results(count);
    if (pages) pages->assign(count, {});
    std::atomic<int> next{0};
    std::atomic<bool> stopped{false};
    std::mutex rendering;
    std::vector<std::future<void>> tasks;
    const auto work = [&]() {
        try {
            // OCR state belongs to one worker and is reused across its pages.
            std::unique_ptr<tesseract::TessBaseAPI> ocr;
            while (!stopped) {
                const int index = next.fetch_add(1);
                if (index >= count) break;
                using Clock = std::chrono::steady_clock;
                auto* metrics = pages ? &(*pages)[index] : nullptr;
                const auto start = metrics ? Clock::now() : Clock::time_point{};
                cv::Mat gray;
                {
                    // A shared Poppler document is accessed only under this lock.
                    std::lock_guard<std::mutex> lock(rendering);
                    std::unique_ptr<poppler::page> page(document->create_page(index));
                    if (!page)
                        throw std::runtime_error("Cannot load page " + std::to_string(index + 1));
                    poppler::page_renderer renderer;
                    renderer.set_image_format(poppler::image::format_bgr24);
                    renderer.set_render_hint(poppler::page_renderer::antialiasing, true);
                    renderer.set_render_hint(poppler::page_renderer::text_antialiasing, true);
                    auto rendered = pdf::render(renderer, *page, contrast_pdf::dpi);
                    if (!rendered.is_valid() || rendered.format() != poppler::image::format_bgr24)
                        throw std::runtime_error("Cannot render page " + std::to_string(index + 1));
                    // Convert while Poppler still owns the render. Only gray escapes the lock.
                    const cv::Mat source(rendered.height(), rendered.width(), CV_8UC3,
                                         rendered.data(), rendered.bytes_per_row());
                    cv::cvtColor(source, gray, cv::COLOR_BGR2GRAY);
                }
                auto geometry = select_grid(gray, metrics != nullptr);
                if (metrics) {
                    metrics->components = std::move(geometry.components);
                    metrics->adaptive = geometry.adaptive;
                }
                results[index].kept = geometry.kept;
                if (geometry.kept && !geometry.grid.empty()) {
                    std::vector<tables_to_json::Word> native;
                    {
                        std::lock_guard<std::mutex> lock(rendering);
                        std::unique_ptr<poppler::page> page(document->create_page(index));
                        if (!page)
                            throw std::runtime_error("Cannot load page " +
                                                     std::to_string(index + 1));
                        native = tables_to_json::page_words(*page);
                    }
                    gray = geometry.source(gray);
                    if (geometry.transform) {
                        for (auto& word : native) {
                            const auto box = geometry.transform->bounds(
                                {word.left * pixels_per_point, word.top * pixels_per_point,
                                 (word.right - word.left) * pixels_per_point,
                                 (word.bottom - word.top) * pixels_per_point});
                            word.left = box.x / pixels_per_point;
                            word.top = box.y / pixels_per_point;
                            word.right = (box.x + box.width) / pixels_per_point;
                            word.bottom = (box.y + box.height) / pixels_per_point;
                        }
                    }
                    tables_to_json::assign_words(geometry.grid, native, &results[index].stats);
                    read_cells(geometry, gray, ocr, metrics);
                    results[index].tables = tables_to_json::export_grid(std::move(geometry.grid));
                }
                if (metrics)
                    metrics->milliseconds =
                        std::chrono::duration<double, std::milli>(Clock::now() - start).count();
            }
        } catch (...) {
            stopped = true;
            throw;
        }
    };
    for (size_t i = 0; i < std::min(workers, static_cast<size_t>(count)); ++i)
        tasks.push_back(std::async(std::launch::async, work));
    // Join every worker before propagating an error or publishing results.
    std::exception_ptr error;
    for (auto& task : tasks) {
        try {
            task.get();
        } catch (...) {
            if (!error) error = std::current_exception();
        }
    }
    if (error) std::rethrow_exception(error);
    return results;
}

} // namespace

ProcessingResult process_pdf(const fs::path& input, size_t workers) {
    return run(input, workers, nullptr);
}

ProcessingResult measure_pdf(const fs::path& input, size_t workers,
                             std::vector<PageMetrics>& pages) {
    return run(input, workers, &pages);
}

void write_result(std::ostream& out, const ProcessingResult& result) {
    out << '[';
    bool first = true;
    int kept = 0;
    for (const auto& page : result) {
        if (!page.kept) continue;
        ++kept;
        // Match debug numbering: pages without tables were removed from its PDF.
        for (const auto& table : page.tables) {
            out << (first ? "\n" : ",\n");
            tables_to_json::write_table(out, kept, table);
            first = false;
        }
    }
    out << (first ? "]\n" : "\n]\n");
}
} // namespace parsing::process_pdf
