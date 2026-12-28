#include "image/binarization.h"
#include "pdf/pdf_enhance_contrast.h"
#include <opencv2/imgproc.hpp>
#include <array>
#include <algorithm>

namespace parsing::binarization {
namespace {
using Histogram = std::array<int, 256>;
int percentile(const Histogram& histogram, int rank) noexcept {
    for (int i = 0; i < 256; ++i)
        if ((rank -= histogram[i]) < 0) return i;
    return 255;
}
} // namespace

int geometry_window(const cv::Mat& gray, int dpi) {
    constexpr int min_tile_px = 8;
    constexpr int tiles_per_inch = 4;
    constexpr int samples_per_inch = 100;
    const int tile = std::max(min_tile_px, dpi / tiles_per_inch);
    const int step = std::max(1, dpi / samples_per_inch);
    Histogram backgrounds{};
    int tiles = 0, dark = 0, samples = 0;
    for (int y = 0; y < gray.rows; y += tile) {
        for (int x = 0; x < gray.cols; x += tile) {
            Histogram values{};
            int count = 0;
            for (int j = y; j < std::min(y + tile, gray.rows); j += step) {
                const auto* row = gray.ptr<uchar>(j);
                for (int i = x; i < std::min(x + tile, gray.cols); i += step) {
                    ++values[row[i]];
                    dark += row[i] < contrast_pdf::default_threshold;
                    ++count;
                }
            }
            // Estimate paper shade from each tile's upper quartile.
            ++backgrounds[percentile(values, count * 3 / 4)];
            ++tiles;
            samples += count;
        }
    }
    constexpr int dark_paper_threshold = 190;
    constexpr int max_uniform_shade_range = 45;
    const int paper_p05 = percentile(backgrounds, tiles / 20);
    const int paper_p95 = percentile(backgrounds, tiles * 19 / 20);
    const int dark_sample_limit = samples / 20;
    const bool shadow =
        dark > dark_sample_limit &&
        (paper_p05 < dark_paper_threshold || paper_p95 - paper_p05 > max_uniform_shade_range);
    // Look for a sustained light rule darker than the paper on both sides.
    // Sampling along the rule avoids skipping thin strokes across it.
    constexpr int min_reach_px = 2;
    constexpr int window_in_stroke_widths = 12;
    const int reach = std::max(min_reach_px, dpi / 50);
    const int min_run_px = std::max(dpi / 5, gray.cols / 20);
    for (int y = reach; y < gray.rows - reach; ++y) {
        const auto* row = gray.ptr<uchar>(y);
        const auto* above = gray.ptr<uchar>(y - reach);
        const auto* below = gray.ptr<uchar>(y + reach);
        int run = 0;
        for (int x = 0; x < gray.cols; x += step) {
            const int contrast = std::min(above[x], below[x]) - row[x];
            if (contrast < rule_contrast || (!shadow && row[x] < contrast_pdf::default_threshold)) {
                run = 0;
                continue;
            }
            if ((run += step) >= min_run_px) {
                int width = 1;
                for (int sign : {-1, 1})
                    for (int d = 1;
                         d < reach && gray.at<uchar>(y + sign * d, x) <= row[x] + contrast / 2; ++d)
                        ++width;
                // Round the DPI-scaled window up to an odd pixel count.
                return (std::max(dpi / 8, window_in_stroke_widths * width) | 1);
            }
        }
    }
    return 0;
}

void prepare_text(const cv::Mat& gray, cv::Mat target, int dpi) {
    constexpr int min_window_px = 3;
    constexpr int text_mean_offset = 12;
    const int max_window_px = std::max(min_window_px, dpi / 5);
    const int window =
        std::clamp(std::min(gray.rows, gray.cols) / 2, min_window_px, max_window_px) | 1;
    cv::adaptiveThreshold(gray, target, 255, cv::ADAPTIVE_THRESH_MEAN_C, cv::THRESH_BINARY, window,
                          text_mean_offset);
}

bool recover_text(const cv::Mat& gray, cv::Mat target, int dpi) {
    constexpr int min_shade_range = 14;
    constexpr int max_fixed_ink_shade = 224;
    constexpr int bright_paper_threshold = 245;
    double darkest, brightest;
    cv::minMaxLoc(gray, &darkest, &brightest);
    if (darkest < contrast_pdf::default_threshold || brightest - darkest < min_shade_range)
        return false;
    cv::Mat ink;
    const bool fixed = darkest <= max_fixed_ink_shade && cv::mean(gray)[0] > bright_paper_threshold;
    if (fixed)
        cv::threshold(gray, ink, max_fixed_ink_shade, 255, cv::THRESH_BINARY_INV);
    else {
        ink.create(gray.size(), CV_8U);
        prepare_text(gray, ink, dpi);
        cv::bitwise_not(ink, ink);
    }
    const auto bounds = cv::boundingRect(ink);
    const int margin = std::max(1, dpi / 100);
    const int min_height_px = 4 * margin;
    const int min_width_px = dpi / 75;
    if (bounds.height < min_height_px || bounds.width < min_width_px || bounds.x < margin ||
        bounds.y < margin || bounds.br().x > gray.cols - margin ||
        bounds.br().y > gray.rows - margin)
        return false;
    // A faded divider can survive either threshold in a narrow cell.
    constexpr int divider_aspect_ratio = 4;
    constexpr double divider_height_fraction = 0.6;
    if (bounds.height > divider_aspect_ratio * bounds.width &&
        bounds.height > divider_height_fraction * gray.rows)
        return false;
    cv::bitwise_not(ink, target);
    return true;
}
} // namespace parsing::binarization
