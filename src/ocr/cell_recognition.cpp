#include "ocr/cell_recognition.h"
#include "debug/ocr_trace.h"
#include "ocr/border_cleanup.h"
#include "ocr/column_profile.h"
#include "ocr/tesseract_utils.h"
#include <opencv2/imgproc.hpp>
#include <tesseract/resultiterator.h>
#include <algorithm>
#include <array>
#include <optional>
#include <stdexcept>
#include <utility>

namespace parsing::text_layer_pdf {
tesseract::TessBaseAPI& WorkerOcr::engine() {
    if (!engine_) {
        auto engine = std::make_unique<tesseract::TessBaseAPI>();
        if (engine->Init(nullptr, "rus+eng", tesseract::OEM_LSTM_ONLY) != 0)
            throw std::runtime_error("Cannot initialize OCR languages: rus+eng");
        engine_ = std::move(engine);
    }
    return *engine_;
}

namespace {
// An already initialized caller engine is guarded even for empty pages.
// Worker pages acquire their guard only when a region needs Tesseract.
class PageOcr {
  public:
    explicit PageOcr(tesseract::TessBaseAPI& api) : state(std::in_place, api) {}
    explicit PageOcr(WorkerOcr& owner) : worker(&owner) {}

    [[nodiscard]] tesseract::TessBaseAPI& engine() {
        if (!state) state.emplace(worker->engine());
        return state->api;
    }

  private:
    WorkerOcr* worker = nullptr;
    std::optional<OcrStateGuard> state;
};

void set_image(tesseract::TessBaseAPI& ocr, const cv::Mat& pixels, int resolution) {
    auto image = make_pix(pixels);
    pixSetResolution(image.get(), resolution, resolution);
    ocr.SetImage(image.get());
    ocr.SetSourceResolution(resolution);
}

enum class ConfidenceCheck { None, PaleInk };
enum class RetryPolicy { Layout, Column };

ConfidenceCheck confidence_check(const CellRegion& cell) noexcept {
    return cell.pale ? ConfidenceCheck::PaleInk : ConfidenceCheck::None;
}

Candidate read_region(tesseract::TessBaseAPI& ocr, const cv::Rect& region,
                      tesseract::PageSegMode mode, Preparation preparation, cv::Point origin,
                      int zoom, ConfidenceCheck check) {
    constexpr int min_pale_confidence = 80;
    ocr.SetPageSegMode(mode);
    ocr.SetRectangle(region.x, region.y, region.width, region.height);
    if (ocr.Recognize(nullptr) != 0) throw std::runtime_error("Cannot recognize OCR region.");
    Candidate result{mode, preparation, {}, {}};
    result.below_confidence =
        check == ConfidenceCheck::PaleInk && ocr.MeanTextConf() < min_pale_confidence;
    std::unique_ptr<tesseract::ResultIterator> iterator(ocr.GetIterator());
    if (!iterator) return result;
    constexpr auto level = tesseract::RIL_WORD;
    do {
        std::unique_ptr<char[]> text(iterator->GetUTF8Text(level));
        int left, top, right, bottom;
        if (!text || !text[0] || !iterator->BoundingBox(level, &left, &top, &right, &bottom))
            continue;
        // Tesseract already includes SetRectangle's offset. Undo only the image transform.
        const cv::Rect box(cv::Point(left / zoom, top / zoom),
                           cv::Point((right + zoom - 1) / zoom, (bottom + zoom - 1) / zoom));
        result.words.push_back({box + origin, text.get(), iterator->Confidence(level)});
    } while (iterator->Next(level));
    return result;
}

Candidate retry_cell(tesseract::TessBaseAPI& ocr, const cv::Mat& gray, const CellLayout& layout,
                     int resolution, ConfidenceCheck check, Preparation preparation,
                     RetryPolicy policy) {
    constexpr double small_glyphs_per_inch = 18.0;
    constexpr int small_glyph_zoom = 2;
    constexpr int min_padding_px = 2;
    constexpr double otsu_padding_ratio = 0.8;
    constexpr double gray_padding_ratio = 0.4;
    const bool otsu = preparation == Preparation::Otsu;
    const int zoom = layout.height < resolution / small_glyphs_per_inch ? small_glyph_zoom : 1;
    const int pad = std::max(
        min_padding_px, cvRound(layout.height * (otsu ? otsu_padding_ratio : gray_padding_ratio)));
    // Include nearby punctuation but leave distant frame remnants outside the crop.
    const int margin = std::max(pad, layout.content.height / 3);
    const auto roi =
        (layout.content + cv::Size(2 * margin, 2 * margin) - cv::Point(margin, margin)) &
        layout.bounds;
    // Thresholding and padding must not modify the source of the next retry.
    cv::Mat crop = gray(roi).clone();
    if (otsu) cv::threshold(crop, crop, 0, 255, cv::THRESH_BINARY | cv::THRESH_OTSU);
    cv::copyMakeBorder(crop, crop, pad, pad, pad, pad, cv::BORDER_CONSTANT, 255);
    if (zoom > 1) cv::resize(crop, crop, {}, zoom, zoom, cv::INTER_CUBIC);
    set_image(ocr, crop, resolution * zoom);
    auto mode = layout.mode;
    if (policy == RetryPolicy::Column) {
        // Keep both passes unrestricted: a whitelist can hide signs, units and code letters.
        mode = tesseract::PSM_SINGLE_LINE;
    } else if (!otsu) {
        if (layout.multiline)
            mode = tesseract::PSM_SPARSE_TEXT;
        else
            mode = mode == tesseract::PSM_SINGLE_LINE ? tesseract::PSM_SINGLE_BLOCK
                                                      : tesseract::PSM_SINGLE_LINE;
    }
    auto result = read_region(ocr, {{}, crop.size()}, mode, preparation,
                              roi.tl() - cv::Point(pad, pad), zoom, check);
    result.source = roi;
    return result;
}

bool profile_evidence(const Candidate& first, const CellLayout& layout) noexcept {
    return !first.below_confidence && !layout.multiline && !first.doubtful &&
           first.score >= profile_score;
}

bool retain_ink(const Candidate& first, const CellLayout& layout,
                const ColumnProfile* profile) noexcept {
    return first.doubtful || (profile && !(first.score >= profile_score) && !layout.multiline);
}

bool contextual_retry(const Candidate& first, const CellLayout& layout, Content type) {
    return !first.below_confidence && !layout.multiline && !layout.content.empty() &&
           suspect(first, type);
}

struct Initial {
    // The request vector is immutable throughout both passes.
    const CellRegion& cell;
    CellLayout layout;
    Candidate reading;
};

Candidate select_reading(Initial& initial, const cv::Mat& gray, tesseract::TessBaseAPI& ocr,
                         int image_dpi, CellStats* stats) {
    auto& [cell, layout, first] = initial;
    const auto type = cell.profile ? cell.profile->type() : Content::Unknown;
    const bool contextual = contextual_retry(first, layout, type);
    std::vector<Candidate> candidates;
    candidates.push_back(std::move(first));
    if (!gray.empty() && (candidates.front().doubtful || contextual)) {
        if (stats) ++stats->retried_cells;
        constexpr std::array retry_order{Preparation::Gray, Preparation::Otsu};
        static_assert(1 + retry_order.size() == max_attempts);
        const auto policy = contextual ? RetryPolicy::Column : RetryPolicy::Layout;
        for (const auto preparation : retry_order) {
            candidates.push_back(retry_cell(ocr, gray(cell.bounds), layout, image_dpi,
                                            confidence_check(cell), preparation, policy));
            evaluate(candidates.back(), layout, image_dpi);
            if (!candidates.back().below_confidence && !candidates.back().text.empty() &&
                candidates.back().text == candidates.front().text)
                break;
        }
    }
    const auto chosen =
        contextual ? select_contextual(candidates, type) : select_candidate(candidates);
    if (cell.trace) {
        const auto retry = contextual ? debug::RetryReason::column : debug::RetryReason::doubtful;
        auto& attempts = cell.trace->attempts;
        attempts.reserve(candidates.size());
        for (const auto& candidate : candidates)
            attempts.emplace_back(candidate, cell.bounds.tl(),
                                  attempts.empty() ? debug::RetryReason::none : retry);
        cell.trace->chosen = chosen;
    }
    auto& winner = candidates[chosen];
    winner.attempts = candidates.size();
    if (stats) {
        stats->calls += winner.attempts;
        stats->retries += winner.attempts - 1;
        if (retry_changed_reading(candidates.front(), winner)) ++stats->changed_retry_cells;
    }
    return std::move(winner);
}

std::vector<tables_to_json::Word>
recognize_regions(const cv::Mat& cleaned, const std::vector<CellRegion>& cells, PageOcr page_ocr,
                  int image_dpi, const cv::Mat& outside, const cv::Mat& gray, CellStats* stats) {
    if (stats) *stats = {};
    std::vector<tables_to_json::Word> words;
    const double scale = pdf::points_per_pixel(image_dpi);
    const auto append = [&](const Candidate& result, cv::Rect cell,
                            std::vector<tables_to_json::Word>& output) {
        for (const auto& word : result.words) {
            const auto box = (word.box + cell.tl()) & cell;
            if (!box.empty())
                output.push_back({box.x * scale, box.y * scale, box.br().x * scale,
                                  box.br().y * scale, word.text});
        }
    };
    if (!outside.empty()) {
        set_image(page_ocr.engine(), outside, image_dpi);
        const cv::Rect page({}, outside.size());
        append(read_region(page_ocr.engine(), page, tesseract::PSM_AUTO, Preparation::Cleaned, {},
                           1, ConfidenceCheck::None),
               page, words);
    }

    std::vector<Initial> initial;
    for (const auto& cell : cells) {
        if (cell.ocr_bounds) *cell.ocr_bounds = {};
        auto layout = analyze_cell(cleaned(cell.bounds), image_dpi);
        if (!layout) {
            if (cell.trace) cell.trace->outcome = debug::Outcome::empty_layout;
            continue;
        }
        // SetRectangle clears recognition results but keeps the page image.
        auto& ocr = page_ocr.engine();
        if (initial.empty()) set_image(ocr, cleaned, image_dpi);
        auto first =
            read_region(ocr, layout->bounds + cell.bounds.tl(), layout->mode, Preparation::Cleaned,
                        -cell.bounds.tl(), 1, confidence_check(cell));
        first.source = layout->bounds;
        evaluate(first, *layout, image_dpi);
        if (cell.profile && profile_evidence(first, *layout))
            cell.profile->observe(first.text, cell.row);
        if (!retain_ink(first, *layout, cell.profile)) layout->ink.release();
        initial.push_back({cell, std::move(*layout), std::move(first)});
    }
    // Freeze first-pass evidence before retrying; later guesses never vote.
    for (auto& entry : initial) {
        const auto& cell = entry.cell;
        const auto winner = select_reading(entry, gray, page_ocr.engine(), image_dpi, stats);
        if (cell.ocr_bounds) *cell.ocr_bounds = winner.source + cell.bounds.tl();
        if (winner.below_confidence) {
            if (cell.trace) cell.trace->outcome = debug::Outcome::rejected;
            continue;
        }
        auto& output = cell.destination ? *cell.destination : words;
        const auto before = output.size();
        append(winner, cell.bounds, output);
        const bool contributed = output.size() > before;
        if (cell.trace) {
            cell.trace->outcome = contributed            ? debug::Outcome::accepted
                                  : winner.words.empty() ? debug::Outcome::no_words
                                                         : debug::Outcome::clipped;
        }
        if (stats && contributed) {
            ++stats->accepted_cells;
            if (cell.pale) ++stats->recognized_pale_cells;
        }
    }
    return words;
}
} // namespace

std::vector<tables_to_json::Word> recognize_cells(const cv::Mat& cleaned, const cv::Mat& gray,
                                                  const std::vector<CellRegion>& cells,
                                                  WorkerOcr& ocr, int image_dpi, CellStats* stats) {
    return recognize_regions(cleaned, cells, PageOcr(ocr), image_dpi, {}, gray, stats);
}

std::vector<tables_to_json::Word> recognize_cells(const cv::Mat& cleaned,
                                                  const std::vector<CellRegion>& cells,
                                                  tesseract::TessBaseAPI& ocr, int image_dpi) {
    return recognize_regions(cleaned, cells, PageOcr(ocr), image_dpi, {}, cleaned, nullptr);
}

std::vector<tables_to_json::Word> recognize_cells(const cv::Mat& cleaned,
                                                  const std::vector<CellRegion>& cells,
                                                  tesseract::TessBaseAPI& ocr, int image_dpi,
                                                  size_t& calls) {
    CellStats stats;
    auto words = recognize_cells(cleaned, cleaned, cells, ocr, image_dpi, stats);
    calls = stats.calls;
    return words;
}

std::vector<tables_to_json::Word> recognize_cells(const cv::Mat& cleaned, const cv::Mat& gray,
                                                  const std::vector<CellRegion>& cells,
                                                  tesseract::TessBaseAPI& ocr, int image_dpi,
                                                  CellStats& stats) {
    return recognize_regions(cleaned, cells, PageOcr(ocr), image_dpi, {}, gray, &stats);
}

std::vector<parsing::tables_to_json::Word>
recognize_image(const cv::Mat& bgr, tesseract::TessBaseAPI& ocr, int image_dpi) {
    if (bgr.empty() || bgr.dims != 2 || bgr.type() != CV_8UC3)
        throw std::invalid_argument("OCR expects a nonempty CV_8UC3 BGR image.");
    if (image_dpi <= 0) throw std::invalid_argument("OCR image DPI must be positive.");

    cv::Mat rgb;
    cv::cvtColor(bgr, rgb, cv::COLOR_BGR2RGB);
    const auto page = prepare_page(bgr, rgb, image_dpi);
    std::vector<CellRegion> regions;
    for (const auto& cell : page.cells) regions.push_back({cell});
    return recognize_regions(page.cleaned, regions, PageOcr(ocr), image_dpi, page.outside, {},
                             nullptr);
}
} // namespace parsing::text_layer_pdf
