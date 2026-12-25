#pragma once
#include "image/line_detection.h"
#include "tables/pdf_extract_tables_from_text_layer.h"
#include <opencv2/imgproc.hpp>
#include <poppler/cpp/poppler-document.h>
#include <poppler/cpp/poppler-image.h>
#include <poppler/cpp/poppler-page-renderer.h>
#include <poppler/cpp/poppler-page.h>
#include <tesseract/baseapi.h>
#include <tesseract/renderer.h>
#include <leptonica/allheaders.h>
#include <algorithm>
#include <cerrno>
#include <filesystem>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>
#include <sys/wait.h>
#include <unistd.h>

namespace parsing::text_layer_pdf {
namespace fs = std::filesystem;
constexpr int dpi = 300;
struct PixDeleter {
    void operator()(PIX* image) const { pixDestroy(&image); }
};
using PixPtr = std::unique_ptr<PIX, PixDeleter>;
void run_qpdf(const std::vector<std::string>& arguments);
fs::path merge_regions(const fs::path& regions, size_t count, const fs::path& directory,
                       const std::string& prefix);
std::vector<cv::Rect> find_cells(const cv::Mat& mask);
// Use the repaired geometry mask without modifying it or the grayscale source.
cv::Mat border_erase_mask(const cv::Mat& gray, const cv::Mat& geometry,
                          const std::vector<cv::Rect>& cells, int image_dpi);
cv::Mat clean_for_ocr(const cv::Mat& rgb, const line_detection::Result& long_lines,
                      const cv::Mat& short_mask, const std::vector<cv::Rect>& cells);
PixPtr make_pix(const cv::Mat& rgb);
void recognize_region(tesseract::TessBaseAPI& ocr, tesseract::TessPDFRenderer& pdf, PIX* image,
                      const cv::Rect& region, tesseract::PageSegMode mode);
// Recognize a nonempty CV_8UC3 BGR page without modifying it or writing files.
// Word bounds use top-left page coordinates in PDF points (72 / image_dpi).
// Results contain outside text first, then cells in find_cells order.
// The caller initializes ocr; recognition results are cleared, not the engine.
// Its page segmentation mode is restored. Do not share ocr concurrently.
std::vector<parsing::tables_to_json::Word>
recognize_image(const cv::Mat& bgr, tesseract::TessBaseAPI& ocr, int image_dpi = dpi);
class ColumnProfile;
struct CellRegion {
    cv::Rect bounds;
    bool pale;
    cv::Rect* ocr_bounds = nullptr; // Optional output in page pixels, valid during this call.
    ColumnProfile* profile = nullptr;
    size_t row = 0;
};
struct CellStats {
    size_t calls = 0;
    size_t retries = 0;
    size_t retried_cells = 0;
};
std::vector<tables_to_json::Word> recognize_cells(const cv::Mat& cleaned, const cv::Mat& gray,
                                                  const std::vector<CellRegion>& cells,
                                                  tesseract::TessBaseAPI& ocr, int image_dpi,
                                                  CellStats& stats);
// Recognize only the requested cells on a cleaned grayscale page; skip outside text.
std::vector<tables_to_json::Word> recognize_cells(const cv::Mat& cleaned,
                                                  const std::vector<CellRegion>& cells,
                                                  tesseract::TessBaseAPI& ocr, int image_dpi);
std::vector<tables_to_json::Word> recognize_cells(const cv::Mat& cleaned,
                                                  const std::vector<CellRegion>& cells,
                                                  tesseract::TessBaseAPI& ocr, int image_dpi,
                                                  size_t& calls);
void process_pdf(const fs::path& input, const std::string& languages = "rus+eng");
} // namespace parsing::text_layer_pdf
