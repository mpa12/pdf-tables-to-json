#include "tables/pdf_extract_tables_from_text_layer.h"
#include <opencv2/imgproc.hpp>
#include <algorithm>
#include <cmath>

namespace parsing::tables_to_json {
namespace {
// Recover a scanned rule's short, fragmented tail at a T junction. Long-run
// detection omits the tiny ink islands after a scan break. Extend only toward
// an existing perpendicular rule, with source ink supporting the entire tail
// apart from sub-point gaps. Do not close the mask or infer rules from text.
void restore_ink_tails(cv::Mat& mask, const cv::Mat& gray, const line_detection::Result& detected,
                       double scale) {
    constexpr double max_gap_points = 0.5;
    constexpr int max_tail_points = 6;
    constexpr int paper_threshold = 200;
    const int gap_limit = static_cast<int>(std::floor(max_gap_points / scale));
    const int missing_limit = static_cast<int>(std::floor(grid_tolerance / scale));
    const int reach = static_cast<int>(std::floor(max_tail_points / scale));
    if (gap_limit < 1) return;
    const cv::Rect frame(0, 0, mask.cols, mask.rows);
    const cv::Mat original = mask.clone();
    for (const auto& segment : detected.segments) {
        if (segment.angle != 0) continue;
        const cv::Point along = segment.horizontal ? cv::Point(1, 0) : cv::Point(0, 1);
        const cv::Point across(-along.y, along.x);
        for (int end : {0, 2}) {
            const auto& e = segment.endpoints;
            const cv::Point start(cvRound(e[end]), cvRound(e[end + 1]));
            const cv::Point direction = along * (end == 0 ? -1 : 1);
            int gap = 0, missing = 0;
            for (int distance = 1; distance <= reach; ++distance) {
                const cv::Point p = start + direction * distance;
                if (!frame.contains(p)) break;
                if (gray.at<uchar>(p) >= paper_threshold) {
                    ++gap;
                    ++missing;
                } else
                    gap = 0;
                if (gap > gap_limit || missing > missing_limit) break;
                // A genuine crossing rule must continue on both sides, not
                // merely be another fragment of the same horizontal stroke.
                bool crossing = true;
                for (int sign : {-1, 1})
                    for (int d = 1; d <= 2 * missing_limit; ++d) {
                        const cv::Point q = p + across * (sign * d);
                        if (!frame.contains(q) || !original.at<uchar>(q)) crossing = false;
                    }
                if (!crossing) continue;
                // A short white gap alone cannot distinguish a spur from a divider.
                if (missing && missing == distance - 1) break;
                cv::line(mask, start, p, cv::Scalar(255), 1);
                break;
            }
        }
    }
}

// Endpoints and widths come from detection, not from proposed bridges.
// The open-tip check still sees earlier repairs in the mutable mask.
struct Rule {
    int first, last, axis, width;
    [[nodiscard]] bool covers(int p) const noexcept { return first <= p && p <= last; }
    [[nodiscard]] int distance(int p) const noexcept { return std::max({first - p, p - last, 0}); }
};

using Rules = std::vector<Rule>;

enum class Direction { Horizontal, Vertical };

void repair_axis(cv::Mat& mask, const Rules& rules, const Rules& cross, Direction direction,
                 double scale) {
    constexpr int min_cell_points = 3;
    constexpr int max_width_ratio = 2;
    constexpr int min_span_to_gap_ratio = 8;
    const int limit = cvFloor(grid_tolerance / scale);
    const int min_cell = cvCeil(min_cell_points / scale);
    const auto point = [direction](int x, int y) {
        return direction == Direction::Horizontal ? cv::Point(x, y) : cv::Point(y, x);
    };
    const auto join = [&](cv::Point a, cv::Point b) { cv::line(mask, a, b, 255); };
    for (const auto& a : rules) {
        for (int sign : {-1, 1}) {
            const int end = sign < 0 ? a.first : a.last;
            const auto start = point(end, a.axis);
            // Reject endpoints embedded in another stroke or an intact border.
            const auto open = [&](int x, int axis, int width) {
                const int radius = std::max(1, width / 2);
                const auto band =
                    cv::Rect(point(x, axis - radius), point(x, axis + radius) + cv::Point(1, 1));
                return (band & cv::Rect({}, mask.size())) == band && !cv::countNonZero(mask(band));
            };
            if (!open(end + sign, a.axis, a.width)) continue;
            // Locate the nearest actual cell edge behind the tip. A second
            // crossing distinguishes a repeated divider from a one-cell spur.
            const Rule* anchor = nullptr;
            bool repeated = false, attached = false;
            for (const auto& c : cross) {
                if (!c.covers(a.axis)) continue;
                const int d = sign * (end - c.axis);
                if (std::abs(d) <= c.width / 2) attached = true;
                if (d < min_cell || !a.covers(c.axis)) continue;
                if (anchor && std::abs(anchor->axis - c.axis) >= min_cell) repeated = true;
                if (!anchor || d < std::abs(end - anchor->axis)) anchor = &c;
            }
            if (attached || !anchor) continue;
            // The opposite side must already meet both perpendicular edges.
            const auto backed = [&](const Rule& other) {
                for (const auto& side : rules) {
                    if (std::abs(side.axis - a.axis) < min_cell || !side.covers(anchor->axis) ||
                        !side.covers(other.axis))
                        continue;
                    if (anchor->covers(side.axis) && other.covers(side.axis)) return true;
                }
                return false;
            };
            if (sign > 0) {
                for (const auto& b : rules) {
                    const int gap = b.first - end - 1;
                    if (gap < 1 || gap > limit || !open(b.first - 1, b.axis, b.width) ||
                        std::max(a.width, b.width) > max_width_ratio * std::min(a.width, b.width) ||
                        std::abs(a.axis - b.axis) > std::max(1, std::min(a.width, b.width) / 2))
                        continue;
                    const Rule* right = nullptr;
                    for (const auto& c : cross) {
                        if (!c.covers(b.axis) || !b.covers(c.axis)) continue;
                        if (!right || c.axis < right->axis) right = &c;
                    }
                    if (!right || right->axis - b.first < min_cell ||
                        gap * min_span_to_gap_ratio > right->axis - anchor->axis || !backed(*right))
                        continue;
                    join(start, point(b.first, b.axis));
                    break;
                }
            }
            for (const auto& c : cross) {
                const int distance = sign * (c.axis - end);
                if (distance <= 0 || distance > limit + 1 ||
                    distance * min_span_to_gap_ratio > std::abs(c.axis - anchor->axis))
                    continue;
                const int missing = c.distance(a.axis);
                if (missing > limit) continue;
                const auto junction = point(c.axis, a.axis);
                if (missing) {
                    // A broken corner needs three surviving sides, not just
                    // two loose strokes aimed at the same point.
                    if (distance > limit || !backed(c)) continue;
                    join(junction, point(c.axis, std::clamp(a.axis, c.first, c.last)));
                } else {
                    if (std::min(a.axis - c.first, c.last - a.axis) < min_cell) continue;
                    if (!repeated || !backed(c)) continue;
                }
                join(start, junction);
                break;
            }
        }
    }
}
} // namespace

void restore_rule_junctions(cv::Mat& mask, const cv::Mat& image,
                            const line_detection::Result& detected, double scale) {
    Rules horizontal, vertical;
    for (const auto& line : detected.segments) {
        if (line.angle != 0) continue;
        const auto& e = line.endpoints;
        const int i = line.horizontal ? 0 : 1;
        (line.horizontal ? horizontal : vertical)
            .push_back(
                {cvRound(e[i]), cvRound(e[i + 2]), cvRound(e[1 - i]), cvRound(line.thickness)});
    }
    if (horizontal.empty() || vertical.empty()) return;
    cv::Mat gray = image;
    if (image.type() != CV_8UC1) cv::cvtColor(image, gray, cv::COLOR_BGR2GRAY);
    restore_ink_tails(mask, gray, detected, scale);
    if (horizontal.size() < 2 || vertical.size() < 2) return;
    repair_axis(mask, horizontal, vertical, Direction::Horizontal, scale);
    repair_axis(mask, vertical, horizontal, Direction::Vertical, scale);
}
} // namespace parsing::tables_to_json
