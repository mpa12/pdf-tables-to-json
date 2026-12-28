#include "tables/table_structure.h"
#include "tables/pdf_filter_table_pages.h"
#include <gtest/gtest.h>

namespace {
using namespace parsing::tables_to_json;
cv::Mat paper() {
    return cv::Mat(480, 800, CV_8UC3, cv::Scalar::all(255));
}
std::vector<Structure> analyze(const cv::Mat& image) {
    auto lines =
        line_detection::detect(image, {parsing::detect_tables_pdf::minimum_fraction, true});
    auto mask = line_detection::rasterize(lines, image.size());
    auto grid = reconstruct_grid(image, lines, mask, render_dpi);
    cv::Mat gray;
    cv::cvtColor(image, gray, cv::COLOR_BGR2GRAY);
    return analyze_structure(grid, lines, mask, gray, render_dpi);
}
TEST(TableStructure, UnevenGridAndMergedHeader) {
    for (bool merged : {false, true}) {
        auto image = paper();
        cv::rectangle(image, {80, 60}, {720, 420}, {}, 2);
        cv::line(image, {80, 140}, {720, 140}, {}, 2);
        cv::line(image, {300, merged ? 140 : 60}, {300, 420}, {}, 2);
        auto groups = analyze(image);
        ASSERT_EQ(groups.size(), 1u);
        auto s = groups.front();
        EXPECT_EQ(s.confidence, Confidence::strong);
        EXPECT_EQ(s.cells, merged ? 3u : 4u);
        EXPECT_EQ(s.shared, merged ? 3u : 4u);
        EXPECT_EQ(s.corners, 4u);
        EXPECT_EQ(s.tees, 4u);
        EXPECT_EQ(s.crosses, merged ? 0u : 1u);
        EXPECT_EQ(s.repeated_x, 3u);
        EXPECT_EQ(s.repeated_y, 3u);
        EXPECT_EQ(s.aligned_rows, merged ? 2u : 3u);
        EXPECT_EQ(s.aligned_columns, merged ? 2u : 3u);
        EXPECT_EQ(s.ends, 0u);
        EXPECT_DOUBLE_EQ(s.open_fraction, 0);
        EXPECT_DOUBLE_EQ(s.support, 1);
    }
}
TEST(TableStructure, NeighboringRowAndColumnStaySeparate) {
    auto image = paper();
    for (int x : {60, 440}) cv::rectangle(image, {x, 60}, {x + 300, 420}, {}, 2);
    cv::line(image, {160, 60}, {160, 420}, {}, 2);
    cv::line(image, {440, 160}, {740, 160}, {}, 2);
    auto groups = analyze(image);
    ASSERT_EQ(groups.size(), 2u);
    for (auto s : groups) {
        EXPECT_EQ(s.cells, 2u);
        EXPECT_EQ(s.tees, 2u);
        EXPECT_EQ(s.shared, 1u);
        EXPECT_EQ(s.confidence, Confidence::strong);
    }
}
TEST(TableStructure, ClassificationFollowsGridGroupsNotLooseLinesOrTraversalOrder) {
    cv::Mat gray(480, 800, CV_8U, cv::Scalar(255));
    cv::line(gray, {10, 20}, {750, 20}, 0, 2);
    for (int x : {60, 440}) cv::rectangle(gray, {x, 60}, {x + 300, 420}, 0, 2);
    cv::line(gray, {160, 60}, {160, 420}, 0, 2);
    const auto lines =
        line_detection::detect(gray, {parsing::detect_tables_pdf::minimum_fraction, true});
    auto mask = line_detection::rasterize(lines, gray.size());
    const auto grid = reconstruct_grid(gray, lines, mask, render_dpi);
    GroupConfidence confidence;
    const auto components = analyze_structure(grid, lines, mask, gray, render_dpi, &confidence);
    ASSERT_EQ(components.size(), 3u);
    ASSERT_EQ(confidence.size(), grid.size());
    for (size_t i = 0; i < grid.size(); ++i) {
        if (grid[i].empty()) {
            EXPECT_FALSE(confidence[i]);
        } else {
            EXPECT_EQ(confidence[i],
                      grid[i].size() == 1 ? Confidence::ambiguous : Confidence::strong);
        }
    }
}
TEST(TableStructure, NestedFramesDoNotShareEdges) {
    auto image = paper();
    cv::rectangle(image, {4, 4}, {795, 475}, {}, 2);
    cv::rectangle(image, {100, 100}, {700, 380}, {}, 2);
    EXPECT_TRUE(parsing::detect_tables_pdf::has_table(image));
    auto groups = analyze(image);
    ASSERT_EQ(groups.size(), 2u);
    EXPECT_EQ(groups[0].confidence, Confidence::unlikely);
    EXPECT_EQ(groups[1].confidence, Confidence::ambiguous);
    EXPECT_LT(groups[0].margin, groups[1].margin);
    for (auto s : groups) EXPECT_EQ(s.shared, 0u);
}
TEST(TableStructure, OpenAndRepairedSectionsAreMeasuredSeparately) {
    auto image = paper();
    cv::rectangle(image, {80, 60}, {720, 420}, {}, 2);
    cv::line(image, {300, 60}, {300, 420}, {}, 2);
    for (int gap : {5, 60}) {
        image(cv::Rect(500, 55, gap, 10)).setTo(cv::Scalar::all(255));
        auto groups = analyze(image);
        ASSERT_EQ(groups.size(), 1u);
        auto s = groups.front();
        if (gap == 5) {
            EXPECT_EQ(s.cells, 2u);
            EXPECT_LT(s.support, 1);
            EXPECT_EQ(s.open_fraction, 0);
        } else {
            EXPECT_EQ(s.cells, 1u);
            EXPECT_EQ(s.ends, 2u);
            EXPECT_GT(s.open_fraction, 0);
            EXPECT_EQ(s.confidence, Confidence::ambiguous);
        }
    }
}
TEST(TableStructure, OpenCrossHasNoFace) {
    auto image = paper();
    cv::line(image, {80, 150}, {720, 150}, {}, 2);
    cv::line(image, {300, 60}, {300, 420}, {}, 2);
    const auto groups = analyze(image);
    ASSERT_EQ(groups.size(), 1u);
    EXPECT_EQ(groups.front().ends, 4u);
    EXPECT_EQ(groups.front().crosses, 1u);
    EXPECT_EQ(groups.front().open_fraction, 1);
    EXPECT_EQ(groups.front().confidence, Confidence::unlikely);
}
} // namespace
