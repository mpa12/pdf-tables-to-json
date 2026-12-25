#pragma once
#include <opencv2/core.hpp>

namespace parsing::binarization {
constexpr int rule_contrast = 16;
// Single-channel, unrotated page. Zero means keep the fixed threshold.
int geometry_window(const cv::Mat& gray, int dpi);
void prepare_text(const cv::Mat& gray, cv::Mat target, int dpi);
// Recover only isolated interior ink in an otherwise empty cell.
bool recover_text(const cv::Mat& gray, cv::Mat target, int dpi);
} // namespace parsing::binarization
