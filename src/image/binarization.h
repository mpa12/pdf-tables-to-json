#pragma once
#include <opencv2/core.hpp>

namespace parsing::binarization {
constexpr int rule_contrast = 16;
// Single-channel, unrotated page. Zero means keep the fixed threshold.
[[nodiscard]] int geometry_window(const cv::Mat& gray, int dpi);
// Both operations write through an existing same-size CV_8UC1 target ROI.
void prepare_text(const cv::Mat& gray, cv::Mat target, int dpi);
// Recover only isolated interior ink in an otherwise empty cell.
// On failure the target remains untouched.
[[nodiscard]] bool recover_text(const cv::Mat& gray, cv::Mat target, int dpi);
} // namespace parsing::binarization
