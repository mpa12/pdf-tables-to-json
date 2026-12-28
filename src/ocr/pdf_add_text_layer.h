#pragma once
#include "ocr/border_cleanup.h"
#include "ocr/cell_recognition.h"
#include "ocr/tesseract_utils.h"
#include <tesseract/renderer.h>
#include <filesystem>
#include <string>
#include <vector>

namespace parsing::text_layer_pdf {
namespace fs = std::filesystem;
void run_qpdf(const std::vector<std::string>& arguments);
fs::path merge_regions(const fs::path& regions, size_t count, const fs::path& directory,
                       const std::string& prefix);
void recognize_region(tesseract::TessBaseAPI& ocr, tesseract::TessPDFRenderer& pdf, PIX* image,
                      const cv::Rect& region, tesseract::PageSegMode mode);
void process_pdf(const fs::path& input, const std::string& languages = "rus+eng");
} // namespace parsing::text_layer_pdf
