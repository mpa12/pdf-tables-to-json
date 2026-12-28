#pragma once
#include <opencv2/core.hpp>

namespace parsing::image {
// Clockwise correction in degrees to apply to the rendered image, not its orientation.
enum class QuarterTurn { identity = 0, clockwise = 90, half = 180, counterclockwise = 270 };

[[nodiscard]] constexpr QuarterTurn inverse(QuarterTurn turn) noexcept {
    if (turn == QuarterTurn::clockwise) return QuarterTurn::counterclockwise;
    if (turn == QuarterTurn::counterclockwise) return QuarterTurn::clockwise;
    return turn;
}

// For inverse mapping, pass the turned size as the source frame.
template <typename T> [[nodiscard]] cv::Size_<T> turned_size(cv::Size_<T> frame, QuarterTurn turn) {
    if (turn == QuarterTurn::clockwise || turn == QuarterTurn::counterclockwise)
        return {frame.height, frame.width};
    return frame;
}

// Identity shares the input storage. Other turns allocate a separate image.
// Empty images stay empty with the same type and the turned dimensions.
[[nodiscard]] cv::Mat turn_image(const cv::Mat& source, QuarterTurn turn);

// Top-left origin, x right and y down. Pixels are zero-based center indices;
// rectangles are half-open, so their right and bottom edges can reach the frame size.
[[nodiscard]] cv::Point turn_pixel(cv::Point pixel, cv::Size frame, QuarterTurn turn);
[[nodiscard]] cv::Rect turn_rect(cv::Rect rect, cv::Size frame, QuarterTurn turn);

// Continuous edges, not pixel indices. Supply the actual source frame extent
// in the same units as the point or box (for example, PDF points).
[[nodiscard]] cv::Point2d turn_point(cv::Point2d point, cv::Size2d frame, QuarterTurn turn);
[[nodiscard]] cv::Rect2d turn_box(cv::Rect2d box, cv::Size2d frame, QuarterTurn turn);
} // namespace parsing::image
