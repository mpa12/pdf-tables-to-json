#include "debug/geometry_pdf.h"
#include "pdf/render.h"
#include "pipeline/grid_selection.h"
#include "support/working_directory.h"
#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <opencv2/imgproc.hpp>

namespace {
using namespace parsing;
using namespace parsing::tables_to_json;
using testing::HasSubstr;
using testing::Not;

struct Page {
    cv::Mat pixels;
    std::string text;
};

Page render(const char* path) {
    auto doc = pdf::open_document(path);
    auto page = pdf::load_page(*doc, 0);
    const auto text = page->text().to_utf8();
    const pdf::Renderer renderer;
    auto image = renderer.render(*page, pdf::default_dpi, "Cannot render geometry");
    return {pdf::pixel_view(image).clone(), std::string(text.begin(), text.end())};
}

TEST(DebugGeometry, SnapshotsBeforeInPlaceRepairAndKeepsSourceUntouched) {
    test_support::WorkingDirectory directory;
    cv::Mat gray(400, 600, CV_8U, cv::Scalar(255));
    for (int x : {40, 260, 550}) cv::line(gray, {x, 30}, {x, 350}, 0);
    for (int y : {30, 130, 350}) cv::line(gray, {40, y}, {550, y}, 0);
    gray(cv::Rect(260, 205, 1, 7)).setTo(255);
    const auto source = gray.clone();
    debug::GridTrace trace;
    auto grid = process_pdf::detail::select_grid(gray, &trace);
    ASSERT_TRUE(grid.kept);
    ASSERT_FALSE(grid.adaptive);
    const auto& fixed = trace.fixed;
    ASSERT_FALSE(fixed.after.empty());
    EXPECT_EQ(fixed.before.at<uchar>(208, 260), 0);
    EXPECT_EQ(fixed.after.at<uchar>(208, 260), 255);
    const auto mask = grid.mask.clone();
    const auto exported = export_grid(grid.grid);
    debug::GeometryPdf writer(".");
    writer.append(gray, fixed, grid.grid, "Page 1");
    writer.publish();
    EXPECT_EQ(cv::norm(source, gray, cv::NORM_INF), 0);
    EXPECT_EQ(cv::norm(mask, grid.mask, cv::NORM_INF), 0);
    EXPECT_EQ(export_grid(grid.grid), exported);
    EXPECT_EQ(fixed.before.at<uchar>(208, 260), 0);
    const auto detected = render("06_detected_lines.pdf");
    const auto crossing = detected.pixels.at<cv::Vec3b>(130, 260);
    EXPECT_GT(crossing[1], crossing[0] + 70);
    EXPECT_GT(crossing[1], crossing[2] + 70);
    const auto repaired = render("07_repaired_lines.pdf");
    const auto added = repaired.pixels.at<cv::Vec3b>(208, 260);
    EXPECT_GT(added[1], added[2] + 50);
    EXPECT_GT(added[1], added[0] + 50);
}

TEST(DebugGeometry, ColorsRemovedAndRetainedPixelsWithoutExtrapolatingIntersections) {
    test_support::WorkingDirectory directory;
    debug::CandidateTrace candidate;
    candidate.lines.segments = {{{50, 80, 450, 80}, true, 0, 5},
                                {{200, 100, 200, 350}, false, 0, 5},
                                {{50, 200, 150, 300}, true, 45, 5}};
    candidate.before = line_detection::rasterize(candidate.lines, {500, 400});
    candidate.after = candidate.before.clone();
    candidate.after(cv::Rect(100, 70, 50, 20)).setTo(0);
    candidate.deskew = 255 - candidate.before;
    debug::GeometryPdf writer(".");
    writer.append(candidate.deskew, candidate, {}, "Page 1");
    writer.publish();
    const auto lines = render("06_detected_lines.pdf");
    const auto near_miss = lines.pixels.at<cv::Vec3b>(80, 200);
    EXPECT_GT(near_miss[2], near_miss[1] + 90);
    const auto orange = lines.pixels.at<cv::Vec3b>(250, 100);
    EXPECT_GT(orange[2], orange[1] + 90);
    EXPECT_GT(orange[1], orange[0] + 30);
    const auto repairs = render("07_repaired_lines.pdf");
    const auto removed = repairs.pixels.at<cv::Vec3b>(80, 120);
    const auto retained = repairs.pixels.at<cv::Vec3b>(80, 170);
    EXPECT_GT(removed[2], removed[0] + 90);
    EXPECT_GT(retained[0], retained[2] + 90);
    EXPECT_EQ(repairs.pixels.at<cv::Vec3b>(85, 120), cv::Vec3b(255, 255, 255));
}

GridCell cell(cv::Rect rect, std::optional<CellRange> range) {
    constexpr double scale = pdf::points_per_pixel(pdf::default_dpi);
    return {
        {rect.x * scale, rect.y * scale, rect.width * scale, rect.height * scale}, rect, {}, range};
}

TEST(DebugGeometry, PreservesSpansGapsAndUnindexedCellsAcrossNearbyTables) {
    test_support::WorkingDirectory directory;
    // Reverse contour order, an empty group, a narrow last column and no R3C3.
    const Grid grid{{cell({730, 50, 250, 200}, std::nullopt)},
                    {},
                    {cell({50, 50, 400, 150}, CellRange{0, 0, 1, 2}),
                     cell({450, 50, 250, 150}, CellRange{0, 2, 1, 1}),
                     cell({50, 200, 200, 300}, CellRange{1, 0, 2, 1}),
                     cell({250, 200, 200, 150}, CellRange{1, 1, 1, 1}),
                     cell({450, 200, 250, 150}, CellRange{1, 2, 1, 1}),
                     cell({250, 350, 200, 150}, CellRange{2, 1, 1, 1}),
                     cell({700, 350, 15, 150}, CellRange{2, 3, 1, 1})}};
    cv::Mat gray(600, 1100, CV_8U, cv::Scalar(255));
    gray(cv::Rect(55, 55, 150, 25)).setTo(0); // Move labels away from source ink.
    debug::CandidateTrace candidate;
    candidate.before = cv::Mat::zeros(gray.size(), CV_8U);
    candidate.confidence = {Confidence::ambiguous, std::nullopt, Confidence::strong};
    debug::GeometryPdf writer(".");
    writer.append(gray, candidate, grid, "Page 1");
    writer.publish();
    const auto tables = render("08_detected_tables.pdf");
    EXPECT_THAT(tables.text, HasSubstr("3 rows, 4 columns, 7 cells, strong"));
    EXPECT_THAT(tables.text, HasSubstr("unindexed, 1 cell, ambiguous"));
    EXPECT_NE(tables.pixels.at<cv::Vec3b>(140, 180), tables.pixels.at<cv::Vec3b>(140, 840));
    const auto rows = render("09_table_rows.pdf");
    const auto columns = render("10_table_columns.pdf");
    const auto cells = render("11_table_cells.pdf");
    for (const auto* page : {&tables, &rows, &columns, &cells}) {
        EXPECT_THAT(page->text, HasSubstr("T1"));
        EXPECT_THAT(page->text, HasSubstr("T2"));
        EXPECT_THAT(page->text, Not(HasSubstr("T3")));
        const auto& image = page->pixels;
        EXPECT_EQ(image.at<cv::Vec3b>(150, 720), cv::Vec3b(255, 255, 255));
        EXPECT_EQ(image.at<cv::Vec3b>(420, 540), cv::Vec3b(255, 255, 255));
        EXPECT_EQ(image.at<cv::Vec3b>(350, 130), image.at<cv::Vec3b>(410, 130));
        EXPECT_EQ(image.at<cv::Vec3b>(120, 250), image.at<cv::Vec3b>(120, 380));
        EXPECT_LT(cv::mean(image(cv::Rect(65, 60, 110, 15)))[2], 80);
    }
    EXPECT_THAT(rows.text, HasSubstr("R2–R3"));
    EXPECT_THAT(columns.text, HasSubstr("C1–C2"));
    EXPECT_THAT(cells.text, HasSubstr("R3C2"));
    EXPECT_THAT(cells.text, HasSubstr("1×2"));
    EXPECT_THAT(cells.text, HasSubstr("2×1"));
    EXPECT_THAT(cells.text, Not(HasSubstr("R3C4")));
    EXPECT_THAT(cells.text, Not(HasSubstr("R3C3")));
    const auto merged = cells.pixels.at<cv::Vec3b>(52, 200);
    EXPECT_GT(merged[0], merged[1] + 90);
    EXPECT_GT(merged[2], merged[1] + 10);
    int red = 0;
    for (int x = 760; x < 930; ++x) {
        const auto p = cells.pixels.at<cv::Vec3b>(52, x);
        red += p[2] > p[0] + 90;
    }
    EXPECT_GT(red, 50);
    EXPECT_LT(red, 145);
}
} // namespace
