#include "tables/pdf_filter_table_pages.h"
#include "pdf/raster_writer.h"
#include <iostream>

namespace parsing::detect_tables_pdf {

bool has_table(const cv::Mat& image) {
    const auto detected = line_detection::detect(image, {minimum_fraction, true});
    return has_table_mask(line_detection::rasterize(detected, image.size()));
}

bool has_table_mask(const cv::Mat& mask) {
    // A closed frame has an interior contour. Unlike a bounding box, this does
    // not turn four disconnected lines or a three-sided frame into a table.
    std::vector<std::vector<cv::Point>> contours;
    std::vector<cv::Vec4i> hierarchy;
    cv::findContours(mask, contours, hierarchy, cv::RETR_TREE, cv::CHAIN_APPROX_SIMPLE);
    for (size_t i = 0; i < contours.size(); ++i) {
        int depth = 0;
        for (int parent = hierarchy[i][3]; parent >= 0; parent = hierarchy[parent][3]) ++depth;
        if (depth % 2 == 0) continue;
        std::vector<cv::Point> corners;
        cv::approxPolyDP(contours[i], corners, 0.015 * cv::arcLength(contours[i], true), true);
        if (corners.size() != 4 || !cv::isContourConvex(corners)) continue;
        bool rectangle = true;
        for (size_t j = 0; j < 4; ++j) {
            const cv::Point2d a = corners[(j + 3) % 4] - corners[j];
            const cv::Point2d b = corners[(j + 1) % 4] - corners[j];
            const double la = cv::norm(a), lb = cv::norm(b);
            // Reject rule thickness and allow up to 10 degrees of scan distortion.
            if (la < 20 || lb < 20 || std::abs(a.dot(b)) > la * lb * std::sin(10 * CV_PI / 180)) {
                rectangle = false;
                break;
            }
        }
        if (rectangle) return true;
    }
    return false;
}

void process_pdf(const fs::path& input) {
    const fs::path output = fs::path("output/detect_tables_docs") / input.filename();
    const int kept_pages = pdf::transform_pdf(
        input, output, dpi,
        [](const cv::Mat& image, int number, int count, const pdf::AppendRaster& append) {
            const bool table = has_table(image);
            std::cout << "Page " << number << '/' << count
                      << (table ? ": table found; kept\n" : ": no table; removed\n");
            if (table) append(image);
        });
    if (kept_pages == 0) std::cout << "No tables found; output PDF not created.\n";
}

} // namespace parsing::detect_tables_pdf
