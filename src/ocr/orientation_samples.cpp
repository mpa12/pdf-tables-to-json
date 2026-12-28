#include "ocr/orientation_samples.h"
#include <opencv2/imgproc.hpp>
#include <algorithm>
#include <optional>
#include <stdexcept>
#include <tuple>

namespace parsing::text_layer_pdf {
namespace {
using tables_to_json::GridCell;
constexpr size_t initial_batch = 8, extra_batch = 4, sample_limit = 20;
constexpr int binary_threshold = 225;

struct Candidate {
    size_t cell;
    int gray_threshold; // Zero means use the cleaned binary.
    double quality;
    int overlaps = 0;
    double separation = 0;
};

// Screen all interiors cheaply. Only label components when a candidate reaches
// the front of the queue. Do not retain masks, even for the short list.
std::optional<Candidate> screen(size_t index, const cv::Mat& binary, const cv::Mat& gray,
                                double scale) {
    constexpr int min_contrast = 14;
    double dark, light;
    cv::minMaxLoc(gray, &dark, &light);
    if (light - dark < min_contrast) return std::nullopt;
    cv::Mat ink = binary < binary_threshold;
    int pixels = cv::countNonZero(ink);
    const double min_ink = 40 * scale * scale;
    int threshold = 0;
    if (pixels < min_ink) {
        // A faint run can be absent from the binary, even with a few dark specks.
        threshold = static_cast<int>(light) - min_contrast + 1;
        ink = gray < threshold;
        pixels = cv::countNonZero(ink);
    }
    if (pixels < min_ink || pixels > 0.45 * ink.total()) return std::nullopt;
    const auto extent = cv::boundingRect(ink);
    const auto [shorter, longer] = std::minmax(extent.width, extent.height);
    if (shorter < 7 * scale || longer < 14 * scale || pixels > 0.85 * extent.area())
        return std::nullopt;
    // Saturate the benefit of more ink: a long title is still only one sample.
    const double quality = std::min(1.0, pixels / (600 * scale * scale)) +
                           std::min(1.0, longer / (100 * scale)) + (light - dark) / 255;
    return Candidate{index, threshold, quality};
}

// Nearby components should overlap on one axis and have a plausible gap on
// the other. The order of the axes and of the labels carries no information.
bool neighbours(cv::Rect a, cv::Rect b) {
    const int dx = std::max(a.x, b.x) - std::min(a.br().x, b.br().x);
    const int dy = std::max(a.y, b.y) - std::min(a.br().y, b.br().y);
    return (dx < 0 && dy >= 0 && dy <= std::max(a.width, b.width)) ||
           (dy < 0 && dx >= 0 && dx <= std::max(a.height, b.height));
}

std::optional<AxisEvidence> sample_hint(const cv::Mat& ink, double scale) {
    cv::Mat labels, stats, centers;
    const int count = cv::connectedComponentsWithStats(ink, labels, stats, centers);
    // Bound the spacing check and reject highly fragmented or very busy cells.
    if (count < 3 || count > 256) return std::nullopt;
    std::vector<cv::Rect> compact;
    int total = 0, supported = 0;
    for (int i = 1; i < count; ++i) {
        const auto* s = stats.ptr<int>(i);
        const cv::Rect box(s[0], s[1], s[2], s[3]);
        const int area = s[cv::CC_STAT_AREA];
        total += area;
        const auto [shorter, longer] = std::minmax(box.width, box.height);
        if (longer < 9 * scale || shorter < 3 * scale || area < 20 * scale * scale ||
            longer > 6 * shorter || area < 0.12 * box.area())
            continue;
        if (box.x == 0 || box.y == 0 || box.br().x == ink.cols || box.br().y == ink.rows)
            return std::nullopt;
        supported += area;
        compact.push_back(box);
    }
    if (supported < 0.55 * total || count - 1 > 5 * static_cast<int>(compact.size()) + 8)
        return std::nullopt;
    size_t paired = 0;
    for (const auto& a : compact) {
        if (std::any_of(compact.begin(), compact.end(),
                        [&](const auto& b) { return neighbours(a, b); }))
            ++paired;
    }
    if (paired < 2 || 2 * paired < compact.size()) return std::nullopt;
    return estimate_text_axis(compact);
}

int shared_axes(const GridCell& a, const GridCell& b) {
    if (a.range && b.range) {
        const auto& x = *a.range;
        const auto& y = *b.range;
        return (x.row < y.row + y.rowspan && y.row < x.row + x.rowspan) +
               (x.column < y.column + y.colspan && y.column < x.column + x.colspan);
    }
    const auto& x = a.interior;
    const auto& y = b.interior;
    return (x.x < y.br().x && y.x < x.br().x) + (x.y < y.br().y && y.y < x.br().y);
}

double distance_squared(cv::Rect a, cv::Rect b, cv::Size table) {
    const double dx = (a.x - b.x + (a.width - b.width) * 0.5) / table.width;
    const double dy = (a.y - b.y + (a.height - b.height) * 0.5) / table.height;
    return dx * dx + dy * dy;
}
} // namespace

size_t orientation_batch_end(size_t used, size_t available) noexcept {
    const size_t limit = std::min(available, sample_limit);
    if (used >= limit) return limit;
    return std::min(limit, used + (used ? extra_batch : initial_batch));
}

std::vector<OrientationSample> orientation_samples(const std::vector<GridCell>& group,
                                                   const cv::Mat& binary, const cv::Mat& gray,
                                                   int dpi) {
    if (group.empty()) return {};
    if (dpi <= 0 || binary.empty() || binary.size() != gray.size() || binary.type() != CV_8UC1 ||
        gray.type() != CV_8UC1)
        throw std::invalid_argument("Expected aligned single-channel byte images and positive DPI");
    const double scale = static_cast<double>(dpi) / pdf::default_dpi;
    cv::Rect table;
    std::vector<Candidate> candidates;
    for (size_t i = 0; i < group.size(); ++i) {
        const auto& box = group[i].interior;
        if (box.x < 0 || box.y < 0 || box.width > gray.cols - box.x ||
            box.height > gray.rows - box.y || std::min(box.width, box.height) < 10 * scale)
            continue;
        table |= box;
        if (auto candidate = screen(i, binary(box), gray(box), scale))
            candidates.push_back(*candidate);
    }
    // Prefer underrepresented rows and columns, then distant, strong samples.
    // The lower physical index resolves ties regardless of heap order.
    const auto rank = [](const Candidate& c) {
        return std::tuple{c.overlaps, -(c.separation + 0.1 * c.quality), c.cell};
    };
    const auto worse = [&](const Candidate& a, const Candidate& b) { return rank(a) > rank(b); };
    std::vector<OrientationSample> samples;
    std::make_heap(candidates.begin(), candidates.end(), worse);
    while (!candidates.empty()) {
        // Rejections do not change relative priorities. Avoid a full scan for
        // each rejected cell in a large grid of isolated marks.
        std::pop_heap(candidates.begin(), candidates.end(), worse);
        const auto choice = candidates.back();
        candidates.pop_back();
        const auto& cell = group[choice.cell];
        const auto box = cell.interior;
        const auto hint = sample_hint(choice.gray_threshold ? gray(box) < choice.gray_threshold
                                                            : binary(box) < binary_threshold,
                                      scale);
        if (!hint) continue;
        samples.push_back({choice.cell, box, *hint});
        if (samples.size() == sample_limit) break;
        for (auto& c : candidates) {
            const auto& other = group[c.cell];
            c.overlaps += shared_axes(other, cell);
            const double distance = distance_squared(other.interior, box, table.size());
            c.separation = samples.size() == 1 ? distance : std::min(c.separation, distance);
        }
        std::make_heap(candidates.begin(), candidates.end(), worse);
    }
    return samples;
}
} // namespace parsing::text_layer_pdf
