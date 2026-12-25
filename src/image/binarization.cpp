#include "image/binarization.h"
#include "pdf/pdf_enhance_contrast.h"
#include <array>
#include <algorithm>

namespace parsing::binarization {
namespace {
using Histogram = std::array<int, 256>;
int percentile(const Histogram& histogram, int rank) {
    for (int i = 0; i < 256; ++i)
        if ((rank -= histogram[i]) < 0) return i;
    return 255;
}
} // namespace

int geometry_window(const cv::Mat& gray, int dpi) {
    const int tile = std::max(8, dpi / 4);
    const int step = std::max(1, dpi / 100);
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
            ++backgrounds[percentile(values, count * 3 / 4)];
            ++tiles;
            samples += count;
        }
    }
    const int low = percentile(backgrounds, tiles / 20);
    const int high = percentile(backgrounds, tiles * 19 / 20);
    const bool shadow = dark > samples / 20 && (low < 190 || high - low > 45);
    // Look for a sustained light rule darker than the paper on both sides.
    // Sampling along the rule avoids skipping thin strokes across it.
    const int reach = std::max(2, dpi / 50);
    const int span = std::max(dpi / 5, gray.cols / 20);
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
            if ((run += step) >= span) {
                int width = 1;
                for (int sign : {-1, 1})
                    for (int d = 1;
                         d < reach && gray.at<uchar>(y + sign * d, x) <= row[x] + contrast / 2; ++d)
                        ++width;
                return (std::max(dpi / 8, 12 * width) | 1);
            }
        }
    }
    return 0;
}

void prepare_text(const cv::Mat& gray, cv::Mat target, int dpi) {
    const int window = std::clamp(std::min(gray.rows, gray.cols) / 2, 3, std::max(3, dpi / 5)) | 1;
    cv::adaptiveThreshold(gray, target, 255, cv::ADAPTIVE_THRESH_MEAN_C, cv::THRESH_BINARY, window,
                          12);
}

bool recover_text(const cv::Mat& gray, cv::Mat target, int dpi) {
    double darkest, brightest;
    cv::minMaxLoc(gray, &darkest, &brightest);
    if (darkest < contrast_pdf::default_threshold || brightest - darkest < 14) return false;
    cv::Mat ink;
    const bool fixed = darkest <= 224 && cv::mean(gray)[0] > 245;
    if (fixed)
        cv::threshold(gray, ink, 224, 255, cv::THRESH_BINARY_INV);
    else {
        ink.create(gray.size(), CV_8U);
        prepare_text(gray, ink, dpi);
        cv::bitwise_not(ink, ink);
    }
    const auto bounds = cv::boundingRect(ink);
    const int margin = std::max(1, dpi / 100);
    if (bounds.height < 4 * margin || bounds.width < dpi / 75 || bounds.x < margin ||
        bounds.y < margin || bounds.br().x > gray.cols - margin ||
        bounds.br().y > gray.rows - margin)
        return false;
    // A faded divider can survive either threshold in a narrow cell.
    if (bounds.height > 4 * bounds.width && bounds.height > 0.6 * gray.rows) return false;
    cv::bitwise_not(ink, target);
    return true;
}
} // namespace parsing::binarization
