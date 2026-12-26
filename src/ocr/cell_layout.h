#pragma once
#include <opencv2/core.hpp>
#include <tesseract/publictypes.h>
#include <optional>

namespace parsing::text_layer_pdf {
struct CellLayout {
    cv::Rect bounds;
    tesseract::PageSegMode mode;
    cv::Mat ink;
    cv::Rect text;
    int height;
    bool border;
    bool multiline;
    cv::Rect content;
};

// Inspect a cleaned grayscale or RGB cell. Bounds are relative to the input.
// No layout means that only background or edge debris remains.
[[nodiscard]] std::optional<CellLayout> analyze_cell(const cv::Mat& cell, int image_dpi);
} // namespace parsing::text_layer_pdf
