#include "ocr/border_cleanup.h"
#include "pdf/coordinates.h"
#include "tables/pdf_extract_tables_from_text_layer.h"
#include <opencv2/imgproc.hpp>
#include <algorithm>
#include <cmath>

namespace parsing::text_layer_pdf {
std::vector<cv::Rect> find_cells(const cv::Mat& mask) {
    std::vector<std::vector<cv::Point>> contours;
    std::vector<cv::Vec4i> hierarchy;
    cv::findContours(mask, contours, hierarchy, cv::RETR_TREE, cv::CHAIN_APPROX_SIMPLE);
    std::vector<cv::Rect> cells;
    for (size_t i = 0; i < contours.size(); ++i) {
        int depth = 0;
        for (int p = hierarchy[i][3]; p >= 0; p = hierarchy[p][3]) ++depth;
        if (depth % 2 == 0) continue;
        const auto bounds = cv::boundingRect(contours[i]);
        // Only closed, approximately rectangular holes are cells. Missing dividers
        // naturally produce merged cells; do not invent boundaries from whitespace.
        if (bounds.width < 12 || bounds.height < 12 ||
            std::abs(cv::contourArea(contours[i])) < 0.85 * bounds.area())
            continue;
        std::vector<cv::Point> corners;
        cv::approxPolyDP(contours[i], corners, 0.015 * cv::arcLength(contours[i], true), true);
        if (corners.size() != 4 || !cv::isContourConvex(corners)) continue;
        bool aligned = true;
        for (size_t c = 0; c < corners.size(); ++c) {
            const auto delta = corners[c] - corners[(c + 1) % corners.size()];
            if (std::min(std::abs(delta.x), std::abs(delta.y)) > 8) aligned = false;
        }
        if (!aligned) continue;
        bool overlaps = false;
        for (const auto& cell : cells)
            if ((cell & bounds).area() > 0) overlaps = true;
        if (!overlaps) cells.push_back(bounds);
    }
    std::sort(cells.begin(), cells.end(), [](const cv::Rect& a, const cv::Rect& b) {
        return a.y == b.y ? a.x < b.x : a.y < b.y;
    });
    return cells;
}

namespace {
// Walk parallel to one edge. The contour bounds include the innermost rule pixel.
// A junction or a touching letter can widen one profile, but not its neighbours.
void trace_edge(const cv::Mat& gray, const cv::Mat& geometry, cv::Mat& erase, cv::Point start,
                cv::Point step, cv::Point inward, int length, int image_dpi, double slope = 0) {
    const int unit = std::clamp(cvRound(static_cast<double>(image_dpi) / pdf::default_dpi), 1, 16);
    const int limit = 8 * unit;
    const cv::Rect page({}, gray.size());
    std::vector<int> widths(length);
    const auto origin = [&](int i) { return start + step * i + inward * cvRound(i * slope); };
    for (int i = 0; i < length; ++i) {
        const auto base = origin(i);
        const auto rule = [&](int d) {
            const auto p = base + inward * d;
            return page.contains(p) && geometry.at<uchar>(p);
        };
        if (!rule(0)) continue;
        int edge = 0, outer = 0;
        while (outer > -limit && rule(outer - 1)) --outer;
        while (edge < limit && rule(edge + 1)) ++edge;
        for (int d = outer; d <= 0; ++d) erase.at<uchar>(base + inward * d) = 255;
        const int thickness = edge - outer + 1;
        const int margin = std::min(limit, 2 * unit + thickness / 2);
        int end = edge;
        int lightest = 0;
        for (int d = edge + 1; d <= edge + margin; ++d) {
            const auto p = base + inward * d;
            if (!page.contains(p) || gray.at<uchar>(p) >= 245) break;
            // A second dark stroke beyond a light valley is not a fringe.
            const int shade = gray.at<uchar>(p);
            if (lightest >= 180 && shade < lightest - 40) break;
            lightest = std::max(lightest, shade);
            end = d;
        }
        widths[i] = end + 1;
        // Protect detached ink and short contacts in the initial fringe.
        // The second pass restores only layers supported along the rule.
        for (int d = edge + 1; edge < limit && d <= edge + 2 * unit; ++d) {
            const auto p = base + inward * d;
            if (page.contains(p) && gray.at<uchar>(p) < 128 && (!rule(d) || d > end))
                erase.at<uchar>(p) = 0;
        }
    }
    // Require sustained support for each extra layer. A short gap in a ragged
    // edge is harmless; a single perpendicular stroke cannot grow the mask.
    const int radius = std::min(5 * unit, length / 3);
    for (int i = 0; i < length; ++i) {
        const auto base = origin(i);
        for (int d = 1; d < widths[i]; ++d) {
            // Farther from the contour, require a longer parallel run. This
            // keeps small serifs and the ends of perpendicular marks intact.
            const int window = d <= 2 * unit ? radius : 3 * radius;
            const int first = std::max(0, i - window), last = std::min(length - 1, i + window);
            const auto p = base + inward * d;
            if (!page.contains(p) || erase.at<uchar>(p) || gray.at<uchar>(p) == 255) continue;
            const int support = std::count_if(widths.begin() + first, widths.begin() + last + 1,
                                              [d](int w) { return w > d; });
            if (support * 2 > last - first + 1 ||
                (d <= 2 * unit && gray.at<uchar>(p) >= 180 && support >= 2))
                erase.at<uchar>(p) = 255;
        }
    }
}
} // namespace

cv::Mat border_erase_mask(const cv::Mat& gray, const cv::Mat& geometry,
                          const std::vector<cv::Rect>& cells, int image_dpi) {
    const int unit = std::clamp(cvRound(static_cast<double>(image_dpi) / pdf::default_dpi), 1, 16);
    cv::Mat erase = cv::Mat::zeros(gray.size(), CV_8U);
    // Keep a narrow fallback at repaired junctions and contour gaps. The
    // profiles below can both retract and extend this provisional fringe.
    for (const auto& cell : cells) cv::rectangle(erase, cell, 255, 8 * unit);
    cv::bitwise_and(geometry, erase, erase);
    cv::dilate(erase, erase,
               cv::getStructuringElement(cv::MORPH_RECT, {4 * unit + 1, 4 * unit + 1}));
    for (const auto& cell : cells) {
        if (cell.empty()) continue;
        const auto last = cell.br() - cv::Point(1, 1);
        for (int sign : {1, -1}) {
            const auto start = sign > 0 ? cell.tl() : last;
            trace_edge(gray, geometry, erase, start, {sign, 0}, {0, sign}, cell.width, image_dpi);
            trace_edge(gray, geometry, erase, start, {0, sign}, {sign, 0}, cell.height, image_dpi);
        }
    }
    return erase;
}

static cv::Mat clean_page(const cv::Mat& rgb, const line_detection::Result& long_lines,
                          const cv::Mat& mask, const std::vector<cv::Rect>& cells, int image_dpi) {
    cv::Mat gray;
    cv::cvtColor(rgb, gray, cv::COLOR_RGB2GRAY);
    auto erase = border_erase_mask(gray, mask, cells, image_dpi);
    // Standalone OCR also reads the space outside cells. Follow both sides of
    // long rules there, but do not treat a long glyph inside a cell as a rule.
    const auto geometry = line_detection::rasterize(long_lines, rgb.size());
    cv::Mat outside = cv::Mat::zeros(rgb.size(), CV_8U);
    for (const auto& line : long_lines.segments) {
        const auto& e = line.endpoints;
        const int axis = line.horizontal ? 0 : 1;
        const double span = e[axis + 2] - e[axis];
        if (std::abs(span) < 1) continue;
        const int sign = span > 0 ? 1 : -1;
        const cv::Point step(line.horizontal ? sign : 0, line.horizontal ? 0 : sign);
        const cv::Point normal(line.horizontal ? 0 : 1, line.horizontal ? 1 : 0);
        const double slope = (e[3 - axis] - e[1 - axis]) / std::abs(span);
        const cv::Point start(cvRound(e[0]), cvRound(e[1]));
        // The rasterizer has square ends. Include ink in a small rounded
        // cap at each measured endpoint, without extending the whole rule.
        const int cap = std::max(1, cvRound(line.thickness / 2 + image_dpi / 150.0));
        for (const auto& point : {start, cv::Point(cvRound(e[2]), cvRound(e[3]))})
            cv::circle(outside, point, cap, 255, cv::FILLED);
        for (int side : {-1, 1})
            trace_edge(gray, geometry, outside, start, step, normal * side,
                       cvRound(std::abs(span)) + 1, image_dpi, slope * side);
    }
    for (const auto& cell : cells) outside(cell).setTo(0);
    cv::bitwise_or(erase, outside, erase);
    cv::Mat cleaned = rgb.clone();
    cleaned.setTo(cv::Scalar::all(255), erase);
    return cleaned;
}

cv::Mat clean_for_ocr(const cv::Mat& rgb, const line_detection::Result& long_lines,
                      const cv::Mat& short_mask, const std::vector<cv::Rect>& cells) {
    return clean_page(rgb, long_lines, short_mask, cells, pdf::default_dpi);
}

PreparedPage prepare_page(const cv::Mat& bgr, const cv::Mat& rgb, int image_dpi) {
    // The shorter detection threshold retains local cell dividers.
    constexpr double divider_fraction = 0.02;
    constexpr double long_rule_fraction = 0.10;
    const auto detected =
        line_detection::detect(bgr, line_detection::Options::at_least(divider_fraction));
    auto mask = line_detection::rasterize(detected, rgb.size());
    tables_to_json::restore_rule_junctions(mask, bgr, detected, pdf::points_per_pixel(image_dpi));
    tables_to_json::remove_crossing_scratches(mask, pdf::points_per_pixel(image_dpi));
    PreparedPage page;
    page.cells = find_cells(mask);
    line_detection::Result long_lines;
    for (const auto& line : detected.segments) {
        const auto& e = line.endpoints;
        const double length = line.horizontal ? std::abs(e[2] - e[0]) : std::abs(e[3] - e[1]);
        if (length + (line.angle == 0 ? 1 : 0) >=
            long_rule_fraction * (line.horizontal ? rgb.cols : rgb.rows))
            long_lines.segments.push_back(line);
    }
    page.cleaned = clean_page(rgb, long_lines, mask, page.cells, image_dpi);
    page.outside = page.cleaned.clone();
    for (const auto& cell : page.cells) page.outside(cell).setTo(cv::Scalar::all(255));
    return page;
}
} // namespace parsing::text_layer_pdf
