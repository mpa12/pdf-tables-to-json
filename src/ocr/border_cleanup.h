#pragma once
#include "image/line_detection.h"
#include <opencv2/core.hpp>
#include <vector>

namespace parsing::text_layer_pdf {
[[nodiscard]] std::vector<cv::Rect> find_cells(const cv::Mat& mask);
// Use the repaired geometry mask without modifying it or the grayscale source.
[[nodiscard]] cv::Mat border_erase_mask(const cv::Mat& gray, const cv::Mat& geometry,
                                        const std::vector<cv::Rect>& cells, int image_dpi);
[[nodiscard]] cv::Mat clean_for_ocr(const cv::Mat& rgb, const line_detection::Result& long_lines,
                                    const cv::Mat& short_mask, const std::vector<cv::Rect>& cells);

// Owned RGB images; the outside pass hides every cell interior.
struct PreparedPage {
    std::vector<cv::Rect> cells;
    cv::Mat cleaned;
    cv::Mat outside;
};
// Both input views describe the same page, in detection and OCR channel order.
[[nodiscard]] PreparedPage prepare_page(const cv::Mat& bgr, const cv::Mat& rgb, int image_dpi);
} // namespace parsing::text_layer_pdf
