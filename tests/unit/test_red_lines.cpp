#include <gtest/gtest.h>
#include "pdf/pdf_highlight_lines.h"
using namespace parsing::red_lines_pdf;

TEST(RedLines, HighlightsOnlyLongRulesWithoutChangingSource) {
    cv::Mat image(1000, 800, CV_8UC3, cv::Scalar(255, 255, 255));
    cv::line(image, {100, 100}, {700, 100}, cv::Scalar(0, 0, 0), 3);
    cv::line(image, {100, 200}, {100, 800}, cv::Scalar(0, 0, 0), 3);
    cv::line(image, {200, 300}, {700, 400}, cv::Scalar(0, 0, 0), 5);
    cv::line(image, {400, 600}, {450, 600}, cv::Scalar(0, 0, 0), 3);
    const auto highlighted = highlight_lines(image);
    const cv::Vec3b red(0, 0, 255), black(0, 0, 0), white(255, 255, 255);
    EXPECT_TRUE((highlighted.at<cv::Vec3b>(100, 400) == red)) << "Horizontal line must be red";
    EXPECT_TRUE((highlighted.at<cv::Vec3b>(500, 100) == red)) << "Vertical line must be red";
    EXPECT_TRUE((highlighted.at<cv::Vec3b>(350, 450) == red)) << "Inclined line must be red";
    EXPECT_TRUE((highlighted.at<cv::Vec3b>(600, 425) == black)) << "Short line must stay unchanged";
    EXPECT_TRUE((highlighted.at<cv::Vec3b>(900, 700) == white)) << "Background must stay unchanged";
    EXPECT_TRUE((image.at<cv::Vec3b>(100, 400) == black)) << "Source image must not change";
}

TEST(RedLines, LeavesBlankPagesUnchanged) {
    cv::Mat blank(1000, 800, CV_8UC3, cv::Scalar(255, 255, 255));
    EXPECT_EQ(cv::norm(blank, highlight_lines(blank), cv::NORM_INF), 0)
        << "Page without lines must stay unchanged";
}
