#include "ocr/text_axis.h"
#include <algorithm>
#include <cmath>

namespace parsing::text_layer_pdf {
namespace {
// Work in a proposed line frame: x along the run, y across it. Use box
// centers rather than ink centroids so stroke weight does not shift a line.
cv::Rect line_frame(cv::Rect box, bool vertical) {
    if (vertical) return {box.y, box.x, box.height, box.width};
    return box;
}

bool run_center(cv::Rect middle, const std::vector<cv::Rect>& components, bool vertical) {
    const auto a = line_frame(middle, vertical);
    bool before = false, after = false;
    for (const auto& box : components) {
        const auto b = line_frame(box, vertical);
        const int gap = std::max(a.x, b.x) - std::min(a.br().x, b.br().x);
        const int height = std::max(a.height, b.height);
        // Allow unequal letter heights and ordinary spaces, but not a detached
        // dot, a broad rule or a distant mark on the same baseline.
        if (gap < 0 || gap > 0.75 * height || std::min(a.height, b.height) < 0.55 * height ||
            std::max(a.width, b.width) > 1.8 * height)
            continue;
        const double offset = (a.y - b.y) + (a.height - b.height) * 0.5;
        if (std::abs(offset) > 0.25 * height) continue;
        if (b.x < a.x)
            before = true;
        else
            after = true;
        if (before && after) return true;
    }
    return false;
}
} // namespace

AxisEvidence estimate_text_axis(const std::vector<cv::Rect>& components) {
    AxisEvidence result;
    result.components = components.size();
    // The selector bounds the component count. Count each middle at most
    // once per axis, even if it has several plausible neighbours on one side.
    for (const auto& box : components) {
        if (run_center(box, components, false)) ++result.horizontal_centers;
        if (run_center(box, components, true)) ++result.vertical_centers;
    }
    // A clean triple is enough. In a busier crop require at least one third
    // of the components as centers and a 3:1 lead over the other axis.
    const auto [weak, strong] = std::minmax(result.horizontal_centers, result.vertical_centers);
    if (strong > 0 && 3 * strong >= result.components && strong >= 3 * weak)
        result.axis =
            strong == result.horizontal_centers ? TextAxis::Horizontal : TextAxis::Vertical;
    return result;
}

TurnOrder axis_candidates(TextAxis axis) noexcept {
    using T = image::QuarterTurn;
    if (axis == TextAxis::Horizontal)
        return {{T::identity, T::half, T::clockwise, T::counterclockwise}, 2};
    if (axis == TextAxis::Vertical)
        return {{T::clockwise, T::counterclockwise, T::identity, T::half}, 2};
    return {{T::identity, T::clockwise, T::half, T::counterclockwise}, 4};
}
} // namespace parsing::text_layer_pdf
