#pragma once

#include <opencv2/core.hpp>
#include <vector>

namespace line_detection {
struct Options {
    double minimum_fraction;
    bool inclusive;

    [[nodiscard]] static constexpr Options at_least(double fraction) noexcept {
        return {fraction, true};
    }
};

// Two endpoints of the centerline, in image pixel coordinates. Thickness is
// the average dark width normal to the line, in pixels (not an erasure margin).
struct Segment {
    cv::Vec4f endpoints;
    bool horizontal;
    double angle;
    double thickness;
};
struct Result {
    std::vector<Segment> segments;
};

// Same axis + inclined detector for every consumer; only the length policy differs.
Result detect(const cv::Mat& image, Options options);
// Explicit, geometry-only rasterization. No source ink lookup or dilation.
cv::Mat rasterize(const Result& result, cv::Size size);
void draw(cv::Mat& image, const Result& result, cv::Scalar color);
} // namespace line_detection
