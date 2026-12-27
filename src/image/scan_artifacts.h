#pragma once
#include <opencv2/core.hpp>
#include <vector>

namespace parsing::scan_artifacts {
enum class Orientation { vertical, horizontal };

// Source pixels, before deskew. Spans follow width changes and omit long gaps.
struct Band {
    Orientation orientation;
    cv::Rect bounds;
    int background; // Nearby paper brightness, 0..255.
    int strength;   // Peak drop from paper, median over supporting strips.
    std::vector<cv::Rect> spans;

    int width() const noexcept {
        return orientation == Orientation::vertical ? bounds.width : bounds.height;
    }
};

// Read-only CV_8UC1 input. Vertical bands first, then horizontal, in image order.
[[nodiscard]] std::vector<Band> detect(const cv::Mat& gray, int dpi);
// Region-local CV_8UC1, 255 for band footprints (including any crossing ink).
[[nodiscard]] cv::Mat mask(const std::vector<Band>& bands, cv::Rect region);
} // namespace parsing::scan_artifacts
