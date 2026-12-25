#include "ocr/cell_layout.h"
#include <gtest/gtest.h>

using namespace parsing::text_layer_pdf;

TEST(CellLayout, SkipsBlankAndThinEdgeTracesButKeepsMinus) {
    cv::Mat cell(100, 200, CV_8U, cv::Scalar(255));
    EXPECT_FALSE(analyze_cell(cell, 300));
    cell.row(0).setTo(0);
    cell.col(0).setTo(0);
    cell.at<uchar>(99, 40) = 0;
    EXPECT_FALSE(analyze_cell(cell, 300));
    cell(cv::Rect(85, 50, 24, 2)).setTo(0);
    const auto layout = analyze_cell(cell, 300);
    ASSERT_TRUE(layout);
    EXPECT_EQ(layout->mode, tesseract::PSM_SINGLE_CHAR);
    EXPECT_EQ(layout->bounds.tl(), cv::Point(75, 40));
}

TEST(CellLayout, GroupsDetachedDotsAndUsesSpacingRatherThanCellWidth) {
    cv::Mat cell(100, 200, CV_8U, cv::Scalar(255));
    cell(cv::Rect(10, 30, 4, 20)).setTo(0);
    cell(cv::Rect(10, 23, 4, 4)).setTo(0);
    EXPECT_EQ(analyze_cell(cell, 300).value().mode, tesseract::PSM_SINGLE_CHAR);
    cell(cv::Rect(18, 30, 12, 20)).setTo(0);
    cell(cv::Rect(33, 47, 3, 5)).setTo(0);
    cell(cv::Rect(40, 30, 12, 20)).setTo(0);
    EXPECT_EQ(analyze_cell(cell, 300).value().mode, tesseract::PSM_SINGLE_WORD);
    cell(cv::Rect(80, 30, 10, 20)).setTo(0);
    EXPECT_EQ(analyze_cell(cell, 300).value().mode, tesseract::PSM_SINGLE_LINE);
    cell(cv::Rect(10, 65, 12, 20)).setTo(0);
    EXPECT_EQ(analyze_cell(cell, 300).value().mode, tesseract::PSM_SINGLE_BLOCK);
}

TEST(CellLayout, KeepsAmbiguousTouchingCharactersInBlock) {
    cv::Mat cell(80, 120, CV_8U, cv::Scalar(255));
    cell(cv::Rect(20, 20, 36, 20)).setTo(0);
    EXPECT_EQ(analyze_cell(cell, 300).value().mode, tesseract::PSM_SINGLE_BLOCK);
}

TEST(CellLayout, UsesLineForUniformRunsWithoutForcingAWord) {
    cv::Mat cell(70, 180, CV_8U, cv::Scalar(255));
    for (int x : {12, 31, 50, 69}) cell(cv::Rect(x, 20, 15, 26)).setTo(0);
    EXPECT_EQ(analyze_cell(cell, 300).value().mode, tesseract::PSM_SINGLE_LINE);
}

TEST(CellLayout, KeepsTinyUprightMarksAndOffLineSpecksInBlock) {
    cv::Mat cell(100, 180, CV_8U, cv::Scalar(255));
    cell(cv::Rect(25, 10, 4, 8)).setTo(0);
    cell(cv::Rect(34, 10, 4, 7)).setTo(0);
    EXPECT_EQ(analyze_cell(cell, 300).value().mode, tesseract::PSM_SINGLE_BLOCK);
    cell.setTo(255);
    for (int x : {40, 62, 84}) cell(cv::Rect(x, 20, 17, 30)).setTo(0);
    cell(cv::Rect(24, 14, 2, 4)).setTo(0);
    EXPECT_EQ(analyze_cell(cell, 300).value().mode, tesseract::PSM_SINGLE_BLOCK);
}
