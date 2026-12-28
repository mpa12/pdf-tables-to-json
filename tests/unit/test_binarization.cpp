#include "image/binarization.h"
#include "pipeline/grid_selection.h"
#include <gtest/gtest.h>
#include <opencv2/imgproc.hpp>

using namespace parsing::binarization;

TEST(Binarization, RequiresSupportedStrokesAndScalesWindow) {
    cv::Mat page(400, 800, CV_8U, cv::Scalar(255));
    EXPECT_EQ(geometry_window(page, 300), 0);
    cv::putText(page, "12345", {40, 100}, cv::FONT_HERSHEY_SIMPLEX, 1, 0, 2);
    EXPECT_EQ(geometry_window(page, 300), 0);
    cv::line(page, {50, 200}, {700, 200}, 221, 2);
    const int window = geometry_window(page, 300);
    EXPECT_GT(window, 1);
    EXPECT_EQ(window % 2, 1);
    EXPECT_GT(geometry_window(page, 600), window);
}

TEST(Binarization, AcceptsExactContrastAndSpanForAdaptiveGeometry) {
    cv::Mat page(100, 800, CV_8U, cv::Scalar(255));
    // At 300 dpi the probe samples every third pixel and requires a 60-pixel run.
    page.row(50).colRange(0, 60).setTo(240);
    EXPECT_EQ(geometry_window(page, 300), 0);
    page.row(50).colRange(0, 57).setTo(239);
    EXPECT_EQ(geometry_window(page, 300), 0);
    page.row(50).colRange(57, 60).setTo(239);
    EXPECT_EQ(geometry_window(page, 300), 37);
}

TEST(GridSelection, AdaptiveTieRequiresNewStrongEvidenceNotJustMoreComponents) {
    using parsing::process_pdf::detail::select_grid;
    using parsing::tables_to_json::Confidence;
    // A bridge connects two frames without giving them a shared cell edge.
    const auto frames = [](cv::Mat& page, int y, int shade) {
        for (int x : {40, 240}) cv::rectangle(page, {x, y}, {x + 120, y + 65}, shade, 2);
        cv::line(page, {160, y + 32}, {240, y + 32}, shade, 2);
    };
    cv::Mat fixed(240, 400, CV_8U, cv::Scalar(255));
    frames(fixed, 25, 0);
    auto upper = select_grid(fixed);
    ASSERT_FALSE(upper.adaptive);
    ASSERT_EQ(upper.largest_group(), 2u);
    ASSERT_EQ(upper.ensure_structure(fixed).size(), 1u);
    EXPECT_EQ(upper.ensure_structure(fixed).front().confidence, Confidence::ambiguous);

    for (bool shared_edge : {false, true}) {
        SCOPED_TRACE(shared_edge);
        cv::Mat pale(fixed.size(), CV_8U, cv::Scalar(255));
        if (shared_edge) {
            cv::rectangle(pale, {40, 130}, {360, 210}, 205, 2);
            cv::line(pale, {170, 130}, {170, 210}, 205, 2);
        } else {
            frames(pale, 130, 205);
        }
        auto lower = select_grid(pale);
        ASSERT_TRUE(lower.adaptive);
        ASSERT_EQ(lower.largest_group(), 2u);
        ASSERT_EQ(lower.ensure_structure(pale).size(), 1u);
        EXPECT_EQ(lower.ensure_structure(pale).front().confidence,
                  shared_edge ? Confidence::strong : Confidence::ambiguous);

        cv::Mat both;
        cv::min(fixed, pale, both);
        auto selected = select_grid(both);
        EXPECT_EQ(selected.largest_group(), 2u);
        EXPECT_EQ(selected.adaptive, shared_edge);
        ASSERT_EQ(selected.ensure_structure(both).size(), shared_edge ? 2u : 1u);
        ASSERT_EQ(selected.mask.size(), both.size());
        EXPECT_EQ(selected.mask.at<uchar>(130, 100) != 0, shared_edge);
    }
}

TEST(Binarization, RecoveryWritesOnlyTheTargetRoiAndOnlyOnSuccess) {
    cv::Mat page(50, 80, CV_8U, cv::Scalar(123));
    const cv::Rect region(10, 5, 60, 40);
    cv::Mat cell(region.size(), CV_8U, cv::Scalar(255));
    const cv::Rect ink(3, 3, 4, 12);
    cell(ink).setTo(224);
    cell.at<uchar>(3, 2) = 224;
    EXPECT_FALSE(recover_text(cell, page(region), 300));
    EXPECT_EQ(cv::countNonZero(page != 123), 0);
    cell.at<uchar>(3, 2) = 255;
    ASSERT_TRUE(recover_text(cell, page(region), 300));
    EXPECT_EQ(cv::countNonZero(page != 123), region.area());
    EXPECT_EQ(cv::countNonZero((page(region) == 0) != (cell == 224)), 0);
}

TEST(Binarization, RejectsTallPaleDividerInsideNarrowCell) {
    cv::Mat cell(80, 24, CV_8U, cv::Scalar(255));
    cv::rectangle(cell, cv::Rect(9, 6, 6, 68), 220, cv::FILLED);
    cv::Mat target(cell.size(), CV_8U, cv::Scalar(255));
    EXPECT_FALSE(recover_text(cell, target, 300));
    EXPECT_EQ(cv::countNonZero(target), target.rows * target.cols);
}

TEST(Binarization, RecoversPaleTextButNotGrayPaperOrEdgeDebris) {
    cv::Mat cell(100, 300, CV_8U, cv::Scalar(215)), target(cell.size(), CV_8U, cv::Scalar(255));
    EXPECT_FALSE(recover_text(cell, target, 300));
    cell.row(0).setTo(255);
    EXPECT_FALSE(recover_text(cell, target, 300));
    cell.setTo(255);
    cv::putText(cell, "123", {50, 70}, cv::FONT_HERSHEY_SIMPLEX, 1.5, 232, 3);
    ASSERT_TRUE(recover_text(cell, target, 300));
    EXPECT_EQ(cv::countNonZero((cell < 255) != (target == 0)), 0);
    cell.col(0).setTo(200);
    EXPECT_FALSE(recover_text(cell, target, 300));
}
