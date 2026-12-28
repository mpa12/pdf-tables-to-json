#pragma once
#include "pdf/coordinates.h"
#include "tables/pdf_extract_tables_from_text_layer.h"
#include <opencv2/core.hpp>
#include <tesseract/baseapi.h>
#include <cstddef>
#include <memory>
#include <vector>

namespace parsing::debug {
struct CellTrace;
}

namespace parsing::text_layer_pdf {
constexpr int dpi = pdf::default_dpi;

// One owner per fast worker. The engine is created on the first readable layout.
class WorkerOcr {
  public:
    [[nodiscard]] bool initialized() const noexcept { return engine_ != nullptr; }
    [[nodiscard]] tesseract::TessBaseAPI& engine();

  private:
    std::unique_ptr<tesseract::TessBaseAPI> engine_;
};

// Recognize a nonempty CV_8UC3 BGR page without modifying it or writing files.
// Word bounds use top-left page coordinates in PDF points (72 / image_dpi).
// Results contain outside text first, then cells in find_cells order.
// The caller initializes ocr; recognition results are cleared, not the engine.
// Its page segmentation mode is restored. Do not share ocr concurrently.
[[nodiscard]] std::vector<tables_to_json::Word>
recognize_image(const cv::Mat& bgr, tesseract::TessBaseAPI& ocr, int image_dpi = dpi);
class ColumnProfile;
// Optional pointers borrow stable, caller-owned storage for this call only.
// A profile is shared by cells in one column and may already contain native votes.
struct CellRegion {
    cv::Rect bounds;
    bool pale = false;
    cv::Rect* ocr_bounds = nullptr; // Optional output in page pixels, valid during this call.
    ColumnProfile* profile = nullptr;
    size_t row = 0;
    debug::CellTrace* trace = nullptr;
    // Append clipped words here instead of returning them in the page-wide list.
    std::vector<tables_to_json::Word>* destination = nullptr;
    cv::Mat corrected{}; // Optional owned cell crop in the aligned grayscale frame.
};
struct CellStats {
    size_t calls = 0;
    size_t retries = 0;
    size_t retried_cells = 0;
    size_t recognized_pale_cells = 0; // Pale regions contributing at least one clipped word.
    size_t changed_retry_cells = 0;   // Chosen retry changed the literal first reading.
    size_t accepted_cells = 0;        // All regions contributing at least one clipped word.
};
// The page views share a coordinate frame. Cleaned supplies the first pass;
// gray supplies retries, or can be empty to disable them.
[[nodiscard]] std::vector<tables_to_json::Word>
recognize_cells(const cv::Mat& cleaned, const cv::Mat& gray, const std::vector<CellRegion>& cells,
                WorkerOcr& ocr, int image_dpi, CellStats* stats);
[[nodiscard]] inline std::vector<tables_to_json::Word>
recognize_cells(const cv::Mat& cleaned, const cv::Mat& gray, const std::vector<CellRegion>& cells,
                WorkerOcr& ocr, int image_dpi, CellStats& stats) {
    return recognize_cells(cleaned, gray, cells, ocr, image_dpi, &stats);
}
[[nodiscard]] std::vector<tables_to_json::Word>
recognize_cells(const cv::Mat& cleaned, const cv::Mat& gray, const std::vector<CellRegion>& cells,
                tesseract::TessBaseAPI& ocr, int image_dpi, CellStats& stats);
// Recognize only the requested cells on a cleaned grayscale page; skip outside text.
[[nodiscard]] std::vector<tables_to_json::Word>
recognize_cells(const cv::Mat& cleaned, const std::vector<CellRegion>& cells,
                tesseract::TessBaseAPI& ocr, int image_dpi);
[[nodiscard]] std::vector<tables_to_json::Word>
recognize_cells(const cv::Mat& cleaned, const std::vector<CellRegion>& cells,
                tesseract::TessBaseAPI& ocr, int image_dpi, size_t& calls);
} // namespace parsing::text_layer_pdf
