#include "image/quarter_turn.h"
#include <stdexcept>

namespace parsing::image {
namespace {
// Reflect the far edge of each reversed axis. Keep the original lengths
// instead of subtracting transformed corners of fractional boxes.
template <typename T> cv::Rect_<T> map_rect(cv::Rect_<T> r, cv::Size_<T> frame, QuarterTurn turn) {
    switch (turn) {
    case QuarterTurn::identity:
        return r;
    case QuarterTurn::clockwise:
        return {frame.height - (r.y + r.height), r.x, r.height, r.width};
    case QuarterTurn::half:
        return {frame.width - (r.x + r.width), frame.height - (r.y + r.height), r.width, r.height};
    case QuarterTurn::counterclockwise:
        return {r.y, frame.width - (r.x + r.width), r.height, r.width};
    }
    throw std::invalid_argument("Invalid quarter turn");
}
} // namespace

cv::Mat turn_image(const cv::Mat& source, QuarterTurn turn) {
    if (turn == QuarterTurn::identity) return source;
    if (source.empty()) return cv::Mat(turned_size(source.size(), turn), source.type());

    cv::Mat result;
    switch (turn) {
    case QuarterTurn::clockwise:
        cv::rotate(source, result, cv::ROTATE_90_CLOCKWISE);
        break;
    case QuarterTurn::half:
        cv::rotate(source, result, cv::ROTATE_180);
        break;
    case QuarterTurn::counterclockwise:
        cv::rotate(source, result, cv::ROTATE_90_COUNTERCLOCKWISE);
        break;
    default:
        throw std::invalid_argument("Invalid quarter turn");
    }
    return result;
}

cv::Point turn_pixel(cv::Point pixel, cv::Size frame, QuarterTurn turn) {
    // The pixel index labels a unit square, unlike a continuous point.
    return map_rect(cv::Rect(pixel, cv::Size(1, 1)), frame, turn).tl();
}

cv::Rect turn_rect(cv::Rect rect, cv::Size frame, QuarterTurn turn) {
    return map_rect(rect, frame, turn);
}

cv::Point2d turn_point(cv::Point2d point, cv::Size2d frame, QuarterTurn turn) {
    return map_rect(cv::Rect2d(point, cv::Size2d()), frame, turn).tl();
}

cv::Rect2d turn_box(cv::Rect2d box, cv::Size2d frame, QuarterTurn turn) {
    return map_rect(box, frame, turn);
}
} // namespace parsing::image
