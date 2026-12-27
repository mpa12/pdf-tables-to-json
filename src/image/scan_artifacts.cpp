#include "image/scan_artifacts.h"
#include <algorithm>
#include <array>
#include <cstdlib>
#include <optional>
#include <utility>

namespace parsing::scan_artifacts {
namespace {
using Profile = std::vector<int>;
constexpr int min_contrast = 12;

int median(Profile& values) {
    const auto middle = values.begin() + values.size() / 2;
    std::nth_element(values.begin(), middle, values.end());
    return *middle;
}

// Treat both orientations as vertical, without allocating a transposed page.
struct Axis {
    const cv::Mat& gray;
    Orientation orientation;
    int length() const { return orientation == Orientation::vertical ? gray.rows : gray.cols; }
    int breadth() const { return orientation == Orientation::vertical ? gray.cols : gray.rows; }
    int edge(int i, int strips) const { return static_cast<int>(length() * 1LL * i / strips); }
    cv::Rect box(int x, int y, int width, int height) const {
        return orientation == Orientation::vertical ? cv::Rect(x, y, width, height)
                                                    : cv::Rect(y, x, height, width);
    }

    // A bright quantile ignores sparse crossing ink. Sample along the band,
    // never across it, so even narrow dips remain at full resolution.
    Profile paper(int begin, int end) const {
        Profile result(breadth());
        constexpr int max_samples = 40;
        std::array<uchar, max_samples> samples;
        const int step = 1 + (end - begin - 1) / max_samples;
        for (int x = 0; x < breadth(); ++x) {
            int n = 0;
            for (int y = begin; y < end; y += step)
                samples[n++] = orientation == Orientation::vertical ? gray.at<uchar>(y, x)
                                                                    : gray.at<uchar>(x, y);
            auto rank = samples.begin() + n * 7 / 10;
            std::nth_element(samples.begin(), rank, samples.begin() + n);
            result[x] = *rank;
        }
        return result;
    }
};

// Use the darker shoulder to avoid mistaking edges of shaded blocks for dips.
int background(const Profile& profile, int x, int reach) {
    const auto shoulder = [&](int direction) {
        const int center = x + direction * reach;
        const int delta = reach / 4;
        const int a = profile[center - delta], b = profile[center], c = profile[center + delta];
        return a + b + c - std::min({a, b, c}) - std::max({a, b, c});
    };
    return std::min(shoulder(-1), shoulder(1));
}

struct Dip {
    int start, end, paper, strength;
    int width() const { return end - start; }
};

Dip measure(const Profile& profile, int x, int reach) {
    const int paper = background(profile, x, reach);
    const int limit = paper - min_contrast;
    if (profile[x] > limit) return {x, x, paper, 0};
    int left = x, darkest = paper;
    while (left > x - reach && profile[left - 1] <= limit) --left;
    int right = left;
    for (; right < x + reach && profile[right] <= limit; ++right)
        darkest = std::min(darkest, profile[right]);
    return {left, right, paper, paper - darkest};
}

bool plausible(const Dip& dip, int dpi) {
    constexpr int min_paper = 185, min_gray = 125, min_strength = 22;
    return dip.width() >= std::max(2, dpi / 75) && dip.width() <= std::max(3, dpi / 20) &&
           dip.paper >= min_paper && dip.strength >= min_strength &&
           dip.paper - dip.strength >= min_gray;
}

// A pale printed rule often has just one antialiased edge level and a
// uniform core. Require an intermediate shade for a graded dip.
bool graded(const Profile& profile, const Dip& dip) {
    const int light = std::max(profile[dip.start], profile[dip.end - 1]);
    const int dark = dip.paper - dip.strength;
    for (int x = dip.start + 1; x < dip.end - 1; ++x) {
        if (profile[x] >= dark + min_contrast && profile[x] <= light - min_contrast) return true;
    }
    return false;
}

std::optional<Band> confirm(const Axis& axis, const std::vector<Profile>& profiles,
                            const Dip& candidate, bool has_gradient, int dpi, int reach) {
    const int strips = static_cast<int>(profiles.size());
    const auto edge = [&](int i) { return axis.edge(i, strips); };
    const int center = candidate.start + candidate.width() / 2;
    Band band{axis.orientation, {}, 0, 0, {}};
    Profile strengths, backgrounds;
    int first = strips, last = -1;
    const int tolerance = std::max(1, dpi / 100);
    const auto append = [&](const Dip& dip, int i) {
        const auto span = axis.box(dip.start, edge(i), dip.width(), edge(i + 1) - edge(i));
        if (!band.spans.empty() &&
            (band.spans.back() | span).area() == band.spans.back().area() + span.area())
            band.spans.back() |= span;
        else
            band.spans.push_back(span);
        band.bounds |= span;
    };
    for (int i = 0; i < strips; ++i) {
        const auto dip = measure(profiles[i], center, reach);
        if (!plausible(dip, dpi) || std::abs(dip.start - candidate.start) > tolerance ||
            std::abs(dip.end - candidate.end) > tolerance ||
            std::abs(dip.strength - candidate.strength) > 40)
            continue;
        first = std::min(first, i);
        strengths.push_back(dip.strength);
        backgrounds.push_back(dip.paper);
        // Bridge a single obscured strip (e.g. a text line), not a long clear gap.
        if (i - last == 2 && last >= 0) append(candidate, i - 1);
        append(dip, i);
        last = i;
    }
    // Require persistence beyond typical table endpoints. With no gradient,
    // only accept a band that reaches both ends and has very few interruptions.
    const int count = static_cast<int>(strengths.size());
    if (count * 3 < strips * 2 || first > strips / 12 || last < strips - 1 - strips / 12)
        return std::nullopt;
    if (!has_gradient && (first != 0 || last != strips - 1 || count * 10 < strips * 9))
        return std::nullopt;
    band.background = median(backgrounds);
    band.strength = median(strengths);
    return band;
}

void inspect(const Axis& axis, int dpi, std::vector<Band>& bands) {
    constexpr int min_strips = 8, max_strips = 64;
    const int strips = std::min(max_strips, axis.length() / std::max(8, dpi / 8));
    const int reach = std::max(4, dpi / 16);
    const int margin = reach + reach / 4;
    if (strips < min_strips || axis.breadth() <= 2 * margin) return;
    const auto edge = [&](int i) { return axis.edge(i, strips); };
    std::vector<Profile> profiles;
    for (int i = 0; i < strips; ++i) profiles.push_back(axis.paper(edge(i), edge(i + 1)));
    Profile typical(axis.breadth()), values(strips);
    for (int x = 0; x < axis.breadth(); ++x) {
        for (int i = 0; i < strips; ++i) values[i] = profiles[i][x];
        typical[x] = median(values);
    }

    for (int x = margin; x < axis.breadth() - margin; ++x) {
        const auto candidate = measure(typical, x, reach);
        if (!candidate.width()) continue;
        x = candidate.end - 1;
        if (!plausible(candidate, dpi)) continue;
        const int center = candidate.start + candidate.width() / 2;
        if (center < margin || center >= axis.breadth() - margin) continue;
        if (auto band = confirm(axis, profiles, candidate, graded(typical, candidate), dpi, reach))
            bands.push_back(std::move(*band));
    }
}
} // namespace

std::vector<Band> detect(const cv::Mat& gray, int dpi) {
    if (gray.empty()) return {};
    CV_Assert(gray.type() == CV_8UC1 && dpi > 0);
    std::vector<Band> bands;
    for (auto orientation : {Orientation::vertical, Orientation::horizontal})
        inspect({gray, orientation}, dpi, bands);
    return bands;
}

cv::Mat mask(const std::vector<Band>& bands, cv::Rect region) {
    if (region.empty()) return {};
    cv::Mat pixels(region.size(), CV_8UC1, cv::Scalar(0));
    for (const auto& band : bands) {
        for (const auto& span : band.spans) {
            const auto clipped = span & region;
            if (!clipped.empty()) pixels(clipped - region.tl()).setTo(255);
        }
    }
    return pixels;
}
} // namespace parsing::scan_artifacts
