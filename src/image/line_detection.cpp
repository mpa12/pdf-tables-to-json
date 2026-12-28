#include "line_detection.h"
#include <opencv2/imgproc.hpp>
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace line_detection {
namespace {
bool qualifies(double span, double threshold, bool inclusive) {
    return inclusive ? span >= threshold : span > threshold;
}

// Track qualifying runs, not connected-component boxes: a short crossing or
// bridge must not turn two separate rules into one thick bounding rectangle.
void axis_segments(const cv::Mat& ink, bool horizontal, Options options, Result& result) {
    const int along = horizontal ? ink.cols : ink.rows;
    const int across = horizontal ? ink.rows : ink.cols;
    const double threshold = options.minimum_fraction * along;
    struct Track {
        int first, last, start, end, count;
        double starts, ends;
    };
    std::vector<Track> tracks;
    for (int row = 0; row < across; ++row) {
        for (int col = 0; col < along;) {
            const auto dark = [&](int p) {
                return horizontal ? ink.at<uchar>(row, p) : ink.at<uchar>(p, row);
            };
            if (!dark(col)) {
                ++col;
                continue;
            }
            const int start = col;
            while (col < along && dark(col)) ++col;
            const int end = col - 1;
            if (!qualifies(col - start, threshold, options.inclusive)) continue;
            auto match = std::find_if(tracks.rbegin(), tracks.rend(), [&](const Track& t) {
                return t.last == row - 1 && std::abs(t.start - start) <= 2 &&
                       std::abs(t.end - end) <= 2;
            });
            if (match == tracks.rend())
                tracks.push_back({row, row, start, end, 1, double(start), double(end)});
            else {
                match->last = row;
                match->start = start;
                match->end = end;
                ++match->count;
                match->starts += start;
                match->ends += end;
            }
        }
    }
    for (const auto& t : tracks) {
        const float center = (t.first + t.last) * 0.5f;
        const float start = static_cast<float>(t.starts / t.count);
        const float end = static_cast<float>(t.ends / t.count);
        result.segments.push_back({horizontal ? cv::Vec4f(start, center, end, center)
                                              : cv::Vec4f(center, start, center, end),
                                   horizontal, 0.0, double(t.count)});
    }
}

// Sample the contiguous dark run nearest the LSD edge. A quarter-pixel step
// reduces normal-direction quantization. Trim two widths at each end of eleven
// samples, then average both width and center offset over the retained samples.
bool centerline(const cv::Mat& ink, const cv::Vec4f& edge, Segment& segment) {
    const cv::Point2f start(edge[0], edge[1]);
    cv::Point2f tangent(edge[2] - edge[0], edge[3] - edge[1]);
    const double length = cv::norm(tangent);
    tangent *= 1.0 / length;
    const cv::Point2f normal(-tangent.y, tangent.x);
    const auto dark = [&](cv::Point2f p) {
        const int x = cvRound(p.x), y = cvRound(p.y);
        return x >= 0 && y >= 0 && x < ink.cols && y < ink.rows && ink.at<uchar>(y, x);
    };
    struct Sample {
        double width, offset;
    };
    std::vector<Sample> samples;
    for (int i = 1; i <= 11; ++i) {
        const cv::Point2f p = start + tangent * (length * i / 12.0);
        double seed = 0;
        bool found = dark(p);
        for (double d = 0.25; !found && d <= 2.0; d += 0.25) {
            for (int sign : {-1, 1}) {
                if (dark(p + normal * (sign * d))) {
                    seed = sign * d;
                    found = true;
                    break;
                }
            }
        }
        if (!found) continue;
        double lo = seed, hi = seed;
        while (dark(p + normal * (lo - 0.25))) lo -= 0.25;
        while (dark(p + normal * (hi + 0.25))) hi += 0.25;
        samples.push_back({hi - lo + 0.25, (hi + lo) / 2.0});
    }
    if (samples.size() < 7) return false;
    std::sort(samples.begin(), samples.end(),
              [](const Sample& a, const Sample& b) { return a.width < b.width; });
    const size_t trim = samples.size() / 5;
    double width = 0, offset = 0;
    for (size_t i = trim; i < samples.size() - trim; ++i) {
        width += samples[i].width;
        offset += samples[i].offset;
    }
    width /= samples.size() - 2 * trim;
    offset /= samples.size() - 2 * trim;
    const auto shift = normal * offset;
    segment.endpoints = {edge[0] + shift.x, edge[1] + shift.y, edge[2] + shift.x,
                         edge[3] + shift.y};
    segment.thickness = width;
    return true;
}

// A scanline through a thick inclined rule is not an independent axis rule.
// Suppress it only when its whole rectangle fits the detected inclined stroke.
// Merely crossing or lying near that stroke is deliberately insufficient.
bool axis_fragment(const Segment& axis, const Segment& inclined) {
    if (axis.angle != 0 || inclined.angle == 0 || axis.horizontal != inclined.horizontal)
        return false;
    const cv::Point2f p(inclined.endpoints[0], inclined.endpoints[1]);
    cv::Point2f t(inclined.endpoints[2] - p.x, inclined.endpoints[3] - p.y);
    const double length = cv::norm(t);
    t *= 1.0 / length;
    const cv::Point2f n(-t.y, t.x);
    for (int endpoint : {0, 2}) {
        const cv::Point2f q(axis.endpoints[endpoint], axis.endpoints[endpoint + 1]);
        for (int sign : {-1, 1}) {
            const cv::Point2f offset =
                axis.horizontal
                    ? cv::Point2f(0, static_cast<float>(sign * (axis.thickness - 1) / 2))
                    : cv::Point2f(static_cast<float>(sign * (axis.thickness - 1) / 2), 0);
            const auto d = q + offset - p;
            const double cap = inclined.thickness / 2 + 2;
            if (d.dot(t) < -cap || d.dot(t) > length + cap ||
                std::abs(d.dot(n)) > inclined.thickness / 2 + 0.75)
                return false;
        }
    }
    return true;
}

// Restore LSD's trimmed corners only at intersections of two detected rules,
// and only if both straight extensions have uninterrupted source support.
// This neither follows connected ink nor changes the measured stroke width.
void supported_corners(const cv::Mat& ink, Result& result) {
    const auto supported = [&](cv::Point2f a, cv::Point2f b) {
        const int steps = std::max(1, cvCeil(cv::norm(b - a) * 4));
        for (int step = 0; step <= steps; ++step) {
            const auto p = a + (b - a) * (float(step) / steps);
            bool found = false;
            for (int y = cvFloor(p.y); y <= cvCeil(p.y); ++y)
                for (int x = cvFloor(p.x); x <= cvCeil(p.x); ++x)
                    if (x >= 0 && y >= 0 && x < ink.cols && y < ink.rows &&
                        cv::norm(p - cv::Point2f(x, y)) <= 0.8 && ink.at<uchar>(y, x))
                        found = true;
            if (!found) return false;
        }
        return true;
    };
    for (size_t i = 0; i < result.segments.size(); ++i) {
        for (size_t j = i + 1; j < result.segments.size(); ++j) {
            auto& a = result.segments[i];
            auto& b = result.segments[j];
            if (a.horizontal == b.horizontal) continue;
            const cv::Point2f p(a.endpoints[0], a.endpoints[1]), q(b.endpoints[0], b.endpoints[1]);
            const cv::Point2f u(a.endpoints[2] - p.x, a.endpoints[3] - p.y);
            const cv::Point2f v(b.endpoints[2] - q.x, b.endpoints[3] - q.y);
            const double cross = u.cross(v);
            if (std::abs(cross) < 0.5 * cv::norm(u) * cv::norm(v)) continue;
            const cv::Point2f corner = p + u * ((q - p).cross(v) / cross);
            for (int ai : {0, 2})
                for (int bi : {0, 2}) {
                    const cv::Point2f ae(a.endpoints[ai], a.endpoints[ai + 1]);
                    const cv::Point2f be(b.endpoints[bi], b.endpoints[bi + 1]);
                    if (cv::norm(corner - ae) > 6 || cv::norm(corner - be) > 6 ||
                        !supported(ae, corner) || !supported(be, corner))
                        continue;
                    a.endpoints[ai] = b.endpoints[bi] = corner.x;
                    a.endpoints[ai + 1] = b.endpoints[bi + 1] = corner.y;
                }
        }
    }
}

bool duplicate(const Segment& a, const Segment& b) {
    if (a.horizontal != b.horizontal || std::abs(a.angle - b.angle) > 0.3) return false;
    const cv::Point2f p(a.endpoints[0], a.endpoints[1]), q(b.endpoints[0], b.endpoints[1]);
    cv::Point2f t(a.endpoints[2] - p.x, a.endpoints[3] - p.y);
    const double length = cv::norm(t);
    if (length == 0) return false;
    t *= 1.0 / length;
    const cv::Point2f n(-t.y, t.x), end(b.endpoints[2], b.endpoints[3]);
    // Center agreement, not edge proximity: nearby parallel rules stay separate.
    const double tolerance = std::min(1.0, 0.25 * std::min(a.thickness, b.thickness) + 0.25);
    if (std::abs((q - p).dot(n)) > tolerance || std::abs((end - p).dot(n)) > tolerance)
        return false;
    double lo = (q - p).dot(t), hi = (end - p).dot(t);
    if (lo > hi) std::swap(lo, hi);
    return std::min(length, hi) - std::max(0.0, lo) >= 0.8 * std::min(length, hi - lo);
}
} // namespace

Result detect(const cv::Mat& image, Options options) {
    if (image.empty() || (image.type() != CV_8UC3 && image.type() != CV_8UC1) ||
        !std::isfinite(options.minimum_fraction) || options.minimum_fraction <= 0 ||
        options.minimum_fraction > 1) {
        throw std::invalid_argument(
            "Line detection requires an 8-bit grayscale or BGR image and a fraction in (0, 1].");
    }
    cv::Mat gray = image, ink;
    if (image.type() != CV_8UC1) cv::cvtColor(image, gray, cv::COLOR_BGR2GRAY);
    cv::threshold(gray, ink, 200, 255, cv::THRESH_BINARY_INV);
    Result result;
    for (bool horizontal : {true, false}) axis_segments(ink, horizontal, options, result);
    std::vector<cv::Vec4f> candidates;
    cv::createLineSegmentDetector(cv::LSD_REFINE_STD)->detect(gray, candidates);
    for (const auto& line : candidates) {
        const double dx = line[2] - line[0], dy = line[3] - line[1];
        const bool horizontal = std::abs(dx) >= std::abs(dy);
        const double angle = std::remainder(std::atan2(dy, dx) * 180.0 / CV_PI, 90.0);
        if (std::abs(angle) <= 0.2) continue;
        const double span = horizontal ? std::abs(dx) : std::abs(dy);
        const double threshold = options.minimum_fraction * (horizontal ? image.cols : image.rows);
        if (!qualifies(span, threshold, options.inclusive)) continue;
        Segment segment{line, horizontal, angle, 0};
        if (!centerline(ink, line, segment)) continue;
        auto existing =
            std::find_if(result.segments.begin(), result.segments.end(),
                         [&](const Segment& other) { return duplicate(other, segment); });
        if (existing == result.segments.end()) result.segments.push_back(segment);
    }
    std::vector<Segment> inclined;
    for (const auto& segment : result.segments)
        if (segment.angle != 0) inclined.push_back(segment);
    result.segments.erase(std::remove_if(result.segments.begin(), result.segments.end(),
                                         [&](const Segment& axis) {
                                             return std::any_of(inclined.begin(), inclined.end(),
                                                                [&](const Segment& line) {
                                                                    return axis_fragment(axis,
                                                                                         line);
                                                                });
                                         }),
                          result.segments.end());
    supported_corners(ink, result);
    return result;
}

void draw(cv::Mat& image, const Result& result, cv::Scalar color) {
    for (const auto& segment : result.segments) {
        const auto& e = segment.endpoints;
        const cv::Point2f a(e[0], e[1]), b(e[2], e[3]);
        const cv::Point2f delta = b - a;
        const double length = cv::norm(delta);
        if (length == 0 || segment.thickness <= 0) continue;
        const cv::Point2f tangent = delta * (0.5 / length);
        const cv::Point2f normal(static_cast<float>(-delta.y * segment.thickness / (2 * length)),
                                 static_cast<float>(delta.x * segment.thickness / (2 * length)));
        // Test pixel centers against the geometric rectangle. Unlike cv::line's
        // thick rounded stroke this adds neither caps nor an extra pixel margin.
        const cv::Point2f vertices[] = {a - tangent - normal, a - tangent + normal,
                                        b + tangent + normal, b + tangent - normal};
        std::vector<cv::Point2f> polygon(std::begin(vertices), std::end(vertices));
        const cv::Rect bounds = cv::boundingRect(polygon) & cv::Rect(0, 0, image.cols, image.rows);
        for (int y = bounds.y; y < bounds.y + bounds.height; ++y) {
            for (int x = bounds.x; x < bounds.x + bounds.width; ++x) {
                const cv::Point2f d = cv::Point2f(x, y) - a;
                const double along = d.dot(delta) / length;
                const double across = (d.x * -delta.y + d.y * delta.x) / length;
                if (along < -0.5 || along >= length + 0.5 || across < -segment.thickness / 2 ||
                    across >= segment.thickness / 2)
                    continue;
                if (image.type() == CV_8UC1)
                    image.at<uchar>(y, x) = cv::saturate_cast<uchar>(color[0]);
                else
                    image.at<cv::Vec3b>(y, x) = cv::Vec3b(cv::saturate_cast<uchar>(color[0]),
                                                          cv::saturate_cast<uchar>(color[1]),
                                                          cv::saturate_cast<uchar>(color[2]));
            }
        }
    }
}

cv::Mat rasterize(const Result& result, cv::Size size) {
    cv::Mat mask = cv::Mat::zeros(size, CV_8UC1);
    draw(mask, result, cv::Scalar(255));
    return mask;
}
} // namespace line_detection
