#pragma once
#include "debug/geometry_pdf.h"

namespace parsing::debug {
enum class OcrView { source, regions, first, confidence, retries };
struct OcrLabel {
    Color color;
    std::string status;
    std::string value{};
    bool alert = false;
};
[[nodiscard]] std::string mode_name(tesseract::PageSegMode mode);
[[nodiscard]] OcrLabel ocr_label(OcrView view, const CellTrace& cell);
} // namespace parsing::debug
