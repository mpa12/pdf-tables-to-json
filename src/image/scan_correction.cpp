#include "image/scan_correction.h"
#include <opencv2/imgproc.hpp>
#include <algorithm>
#include <utility>

namespace parsing::scan_artifacts {
namespace {
constexpr int min_paper = 185, min_shade = 125, min_strength = 22;

// Work in (across, along) coordinates for either orientation.
cv::Rect orient(cv::Rect box, Orientation direction) {
    return direction == Orientation::vertical ? box : cv::Rect(box.y, box.x, box.height, box.width);
}

// Estimate a column of paper along the band. The upper quartile resists
// crossing ink and intersections without using isolated white highlights.
int paper(const cv::Mat& source, Orientation direction, int x, int begin, int end) {
    std::vector<uchar> samples;
    samples.reserve(end - begin);
    for (int y = begin; y < end; ++y) {
        samples.push_back(direction == Orientation::vertical ? source.at<uchar>(y, x)
                                                             : source.at<uchar>(x, y));
    }
    auto rank = samples.begin() + samples.size() * 3 / 4;
    std::nth_element(samples.begin(), rank, samples.end());
    return *rank;
}

std::vector<double> profile(const cv::Mat& source, const Band& band, cv::Rect strip, int dpi) {
    const int breadth = band.orientation == Orientation::vertical ? source.cols : source.rows;
    const auto sample = [&](int x) {
        return paper(source, band.orientation, x, strip.y, strip.br().y);
    };
    // Take the median of several parallel tracks beside the shadow, allowing
    // a single shoulder near a page edge. Require real local paper samples.
    std::vector<int> nearby;
    const int reach = std::max(3, dpi / 50);
    for (int d = reach; d < 2 * reach; ++d) {
        if (strip.x >= d) nearby.push_back(sample(strip.x - d));
        if (strip.br().x - 1 + d < breadth) nearby.push_back(sample(strip.br().x - 1 + d));
    }
    if (nearby.size() < 3) return {};
    auto middle = nearby.begin() + nearby.size() / 2;
    std::nth_element(nearby.begin(), middle, nearby.end());
    const int background = *middle;
    if (background < min_paper) return {};

    constexpr double max_gain = 1.8;
    constexpr int min_drop = 12, strength_tolerance = 40;
    std::vector<double> gains(strip.width, 1.0);
    int peak = 0;
    for (int x = strip.x; x < strip.br().x; ++x) {
        const int shade = sample(x);
        const int drop = background - shade;
        if (shade < min_shade || drop < min_drop || drop > band.strength + strength_tolerance)
            continue;
        peak = std::max(peak, drop);
        gains[x - strip.x] = std::min(max_gain, static_cast<double>(background) / shade);
    }
    if (peak < min_strength || peak < band.strength - strength_tolerance) return {};
    return gains;
}
} // namespace

Correction::Correction(const cv::Mat& source, const std::vector<Band>& bands, int dpi) {
    if (source.empty() || dpi <= 0) return;
    CV_Assert(source.type() == CV_8UC1);
    const cv::Rect page({}, source.size());
    const int length = std::max(16, dpi / 3);
    for (const auto& band : bands) {
        if (band.background < min_paper || band.background > 255 || band.strength < min_strength ||
            band.strength > band.background - min_shade)
            continue;
        for (const auto& span : band.spans) {
            const auto box = orient(span & band.bounds & page, band.orientation);
            if (box.empty() || box.height < std::max(8, dpi / 10)) continue;
            // Split evenly so the tail has the same sample support as the rest.
            const int count = std::max(1, box.height / length);
            const auto edge = [&](int i) {
                return box.y + static_cast<int>(box.height * 1LL * i / count);
            };
            for (int i = 0; i < count; ++i) {
                const cv::Rect strip(box.x, edge(i), box.width, edge(i + 1) - edge(i));
                auto gains = profile(source, band, strip, dpi);
                if (!gains.empty())
                    strips_.push_back(
                        {orient(strip, band.orientation), band.orientation, std::move(gains)});
            }
        }
    }
}

cv::Mat Correction::apply(const cv::Mat& page, cv::Rect region,
                          const std::optional<rotate_pdf::Rotation>& transform) const {
    region &= cv::Rect({}, page.size());
    if (region.empty()) return {};
    CV_Assert(page.type() == CV_8UC1 && (!transform || page.size() == transform->size));
    auto result = page(region).clone();
    cv::Matx23d inverse;
    if (transform) cv::invertAffineTransform(transform->matrix, inverse);
    for (const auto& strip : strips_) {
        const auto bounds = strip.bounds;
        auto area = bounds;
        if (transform) {
            const auto mapped = transform->bounds(bounds);
            area = cv::Rect({cvFloor(mapped.x), cvFloor(mapped.y)},
                            cv::Point(cvCeil(mapped.br().x), cvCeil(mapped.br().y)));
        }
        area &= region;
        for (int y = area.y; y < area.br().y; ++y) {
            const auto* original = page.ptr<uchar>(y);
            auto* output = result.ptr<uchar>(y - region.y);
            for (int x = area.x; x < area.br().x; ++x) {
                cv::Point source(x, y);
                if (transform) {
                    // Map pixel centers, not just bounding boxes. Only the gain
                    // profile moves; the aligned crop is never resampled.
                    const auto p = inverse * cv::Vec3d(x, y, 1);
                    source = {cvRound(p[0]), cvRound(p[1])};
                    if (!bounds.contains(source)) continue;
                }
                const int offset = strip.orientation == Orientation::vertical ? source.x - bounds.x
                                                                              : source.y - bounds.y;
                // Always scale the original, even where bands cross. Taking the
                // maximum preserves erased white borders and makes order irrelevant.
                auto& pixel = output[x - region.x];
                pixel = std::max(pixel, cv::saturate_cast<uchar>(original[x] * strip.gain[offset]));
            }
        }
    }
    return result;
}
} // namespace parsing::scan_artifacts
