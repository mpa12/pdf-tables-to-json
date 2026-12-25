#include "image/binarization.h"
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
