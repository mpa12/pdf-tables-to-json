#include "debug/geometry_pdf.h"
#include "pdf/coordinates.h"
#include <opencv2/imgproc.hpp>
#include <algorithm>
#include <cmath>

namespace parsing::debug {
namespace {
// Only intersect finite, perpendicular-family centerlines. In particular, never
// extend a broken rule into a gap or use ink added during reconstruction.
void intersections(cairo_t* cr, const CandidateTrace& trace) {
    const cv::Rect frame({}, trace.before.size());
    for (const auto& a : trace.lines.segments) {
        if (!a.horizontal) continue;
        const auto& e = a.endpoints;
        const cv::Point2d p(e[0], e[1]), u(e[2] - p.x, e[3] - p.y);
        for (const auto& b : trace.lines.segments) {
            if (b.horizontal) continue;
            const auto& f = b.endpoints;
            const cv::Point2d q(f[0], f[1]), v(f[2] - q.x, f[3] - q.y);
            const double cross = u.cross(v);
            if (!cross) continue;
            const double t = (q - p).cross(v) / cross, s = (q - p).cross(u) / cross;
            if (t < 0 || t > 1 || s < 0 || s > 1) continue;
            const auto point = p + t * u;
            const cv::Point pixel(cvRound(point.x), cvRound(point.y));
            if (!frame.contains(pixel) || !trace.before.at<uchar>(pixel) ||
                trace.deskew.at<uchar>(pixel) >= 128)
                continue;
            cairo_arc(cr, point.x + 0.5, point.y + 0.5, 5, 0, 2 * CV_PI);
            green.paint(cr);
            cairo_fill_preserve(cr);
            cairo_set_source_rgb(cr, 1, 1, 1);
            cairo_set_line_width(cr, 1);
            cairo_stroke(cr);
        }
    }
}

void draw_lines(cairo_t* cr, const CandidateTrace& trace) {
    constexpr double scale = pdf::points_per_pixel(pdf::default_dpi);
    cairo_scale(cr, scale, scale);
    for (const auto& segment : trace.lines.segments) {
        const auto& e = segment.endpoints;
        (segment.angle != 0 ? orange : segment.horizontal ? red : blue).paint(cr);
        cairo_set_line_width(cr, std::max(2., segment.thickness));
        cairo_move_to(cr, e[0] + 0.5, e[1] + 0.5);
        cairo_line_to(cr, e[2] + 0.5, e[3] + 0.5);
        cairo_stroke(cr);
    }
    intersections(cr, trace);
}

cv::Mat repairs(const cv::Mat& aligned, const CandidateTrace& trace) {
    cv::Mat colored;
    cv::cvtColor(aligned, colored, cv::COLOR_GRAY2BGR);
    colored.setTo(blue.bgr(), trace.before);
    if (!trace.after.empty()) {
        colored.setTo(green.bgr(), trace.after > trace.before);
        colored.setTo(red.bgr(), trace.after < trace.before);
    }
    return colored;
}
} // namespace

GeometryPdf::GeometryPdf(const std::filesystem::path& run)
    : detected_(run / "06_detected_lines.pdf"), repaired_(run / "07_repaired_lines.pdf"),
      tables_(run / "08_detected_tables.pdf"), rows_(run / "09_table_rows.pdf"),
      columns_(run / "10_table_columns.pdf"), cells_(run / "11_table_cells.pdf") {}

void GeometryPdf::append(const cv::Mat& aligned, const CandidateTrace& winner,
                         const tables_to_json::Grid& grid, const std::string& status) {
    detected_.append(
        aligned, status, [&](cairo_t* cr) { draw_lines(cr, winner); },
        {"Red: horizontal   Blue: vertical   Orange: slanted   Green dot: intersection"});
    repaired_.append(repairs(aligned, winner), status, {},
                     {winner.after.empty() ? "Repair skipped   Blue: detected mask"
                                           : "Blue: unchanged   Green: added   Red: removed"});
    append_tables(aligned, grid, winner.confidence, status);
}

void GeometryPdf::publish(int expected_pages) {
    for (auto* stage : {&detected_, &repaired_, &tables_, &rows_, &columns_, &cells_})
        stage->publish(expected_pages);
}
} // namespace parsing::debug
