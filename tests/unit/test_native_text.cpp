#include "pipeline/page_processing.h"
#include "pdf/coordinates.h"
#include <gtest/gtest.h>

namespace {
using parsing::process_pdf::detail::native_text_covers_ink;
using parsing::tables_to_json::GridCell;

parsing::tables_to_json::Word word(cv::Rect box) {
    constexpr double scale = parsing::pdf::points_per_pixel(parsing::pdf::default_dpi);
    return {box.x * scale, box.y * scale, box.br().x * scale, box.br().y * scale, "123"};
}

TEST(NativeText, AcceptsExactlyFivePercentMissingInkAndCountsOnlyShadesBelow225) {
    const cv::Rect region(10, 10, 90, 40);
    const cv::Rect box(40, 20, 19, 10);
    const GridCell cell{{}, region, {word(box)}};
    cv::Mat page(60, 110, CV_8U, cv::Scalar(255));
    page(box).setTo(224);
    page(cv::Rect(65, 20, 1, 10)).setTo(0);
    page.at<uchar>(20, 66) = 225;
    EXPECT_TRUE(native_text_covers_ink(cell, region, page));
    page.at<uchar>(20, 66) = 224;
    EXPECT_FALSE(native_text_covers_ink(cell, region, page));
}

TEST(NativeText, RoundsOriginAndExtentSeparatelyBeforeClippingToTheCell) {
    const cv::Rect region(8, 8, 16, 16);
    cv::Mat page(32, 32, CV_8U, cv::Scalar(255));
    // 2.5 pt starts at 10.42 px; 1.3 pt spans 5.42 px. Rounding the far
    // edge instead would incorrectly cover pixel 15 on either axis.
    const GridCell cell{{}, region, {{2.5, 2.5, 3.8, 3.8, "X"}}};
    page.at<uchar>(10, 10) = 0;
    page.at<uchar>(14, 14) = 0;
    EXPECT_TRUE(native_text_covers_ink(cell, region, page));
    page.at<uchar>(14, 15) = 0;
    EXPECT_FALSE(native_text_covers_ink(cell, region, page));
    page.at<uchar>(14, 15) = 255;
    page.at<uchar>(15, 14) = 0;
    EXPECT_FALSE(native_text_covers_ink(cell, region, page));
}

TEST(NativeText, RequiresDistinctVisibleInkAndDecodableTextForEveryWord) {
    const cv::Rect region(5, 5, 60, 30);
    const cv::Rect first(10, 10, 12, 12), second(35, 10, 12, 12);
    cv::Mat page(40, 70, CV_8U, cv::Scalar(255));
    GridCell cell{{}, region, {word(first), word(second)}};
    EXPECT_FALSE(native_text_covers_ink(cell, region, page));
    page(first).setTo(0);
    EXPECT_FALSE(native_text_covers_ink(cell, region, page));
    cell.words.back() = word(first);
    EXPECT_FALSE(native_text_covers_ink(cell, region, page));
    cell.words.back() = word(second);
    page(second).setTo(0);
    EXPECT_TRUE(native_text_covers_ink(cell, region, page));
    cell.words.back().text = "1�3";
    EXPECT_FALSE(native_text_covers_ink(cell, region, page));
}

TEST(NativeText, RequiresADetachedSignWithinOneTextHeight) {
    const cv::Rect region(10, 10, 120, 60);
    const cv::Rect box(60, 20, 60, 40);
    const GridCell cell{{}, region, {word(box)}};
    const auto covered = [&](int gap, int width, int height) {
        cv::Mat page(80, 140, CV_8U, cv::Scalar(255));
        page(box).setTo(0);
        page(cv::Rect(box.x - gap - width, 38, width, height)).setTo(0);
        return native_text_covers_ink(cell, region, page);
    };
    EXPECT_FALSE(covered(1, 6, 3));
    EXPECT_FALSE(covered(39, 6, 3));
    EXPECT_TRUE(covered(40, 6, 3));
    EXPECT_TRUE(covered(0, 6, 3));
    EXPECT_TRUE(covered(1, 5, 2));
    EXPECT_TRUE(covered(1, 6, 4));
}

TEST(NativeText, AllowsExactlyTenPercentClippingAndHalfOverlap) {
    const cv::Rect region(10, 10, 90, 40);
    cv::Mat page(60, 110, CV_8U, cv::Scalar(255));
    page(cv::Rect(10, 20, 26, 10)).setTo(0);
    GridCell cell{{}, region, {word({8, 20, 20, 10}), word({18, 20, 20, 10})}};
    EXPECT_TRUE(native_text_covers_ink(cell, region, page));
    cell.words.back() = word({17, 20, 20, 10});
    EXPECT_FALSE(native_text_covers_ink(cell, region, page));
    cell.words = {word({7, 20, 20, 10}), word({18, 20, 20, 10})};
    EXPECT_FALSE(native_text_covers_ink(cell, region, page));
}
} // namespace
