#include "image/scan_artifacts.h"
#include <gtest/gtest.h>
#include <opencv2/imgproc.hpp>

namespace {
using namespace parsing::scan_artifacts;

TEST(ScanArtifacts, LocalizesCrossingBandsAndClipsToNonContiguousSourceRegions) {
    cv::Mat backing(840, 730, CV_8U, cv::Scalar(245));
    auto page = backing(cv::Rect(25, 30, 660, 780));
    const cv::Rect vertical(181, 0, 7, page.rows), horizontal(0, 295, page.cols, 6);
    page(vertical).setTo(185);
    page(horizontal).setTo(210);
    const auto original = backing.clone();
    const auto bands = detect(page, 300);
    ASSERT_EQ(bands.size(), 2u);
    EXPECT_EQ(bands[0].orientation, Orientation::vertical);
    EXPECT_EQ(bands[0].bounds, vertical);
    EXPECT_EQ(bands[0].background, 245);
    EXPECT_EQ(bands[0].strength, 60);
    EXPECT_EQ(bands[1].orientation, Orientation::horizontal);
    EXPECT_EQ(bands[1].bounds, horizontal);
    EXPECT_EQ(bands[1].width(), 6);
    EXPECT_EQ(bands[1].strength, 35);
    cv::Mat expected(page.size(), CV_8U, cv::Scalar(0));
    expected(vertical).setTo(255);
    expected(horizontal).setTo(255);
    for (const cv::Rect region :
         {cv::Rect({}, page.size()), cv::Rect(185, 294, 80, 60), cv::Rect(10, 10, 40, 50)}) {
        const auto actual = mask(bands, region);
        ASSERT_EQ(actual.size(), region.size());
        EXPECT_EQ(cv::countNonZero(actual != expected(region)), 0);
    }
    EXPECT_EQ(cv::countNonZero(backing != original), 0);
}

TEST(ScanArtifacts, FollowsInterruptedGradedStripeAcrossInkAndPaperChangesAtDifferentDpi) {
    for (int dpi : {150, 300, 600}) {
        SCOPED_TRACE(dpi);
        const int unit = dpi / 150;
        cv::Mat page(480 * unit, 360 * unit, CV_8U);
        cv::Mat expected(page.size(), CV_8U, cv::Scalar(0));
        for (int y = 0; y < page.rows; ++y) {
            const int paper = 235 + 20 * y / page.rows;
            page.row(y).setTo(paper);
            if (y >= 270 * unit && y < 320 * unit) continue;
            const int width = y < 270 * unit ? 5 : 6;
            for (int i = 0; i < width; ++i) {
                const int start = (115 + i) * unit;
                const int dip = 20 + 20 * std::min(i, width - i - 1);
                page.row(y).colRange(start, start + unit).setTo(paper - dip);
                expected.row(y).colRange(start, start + unit).setTo(255);
            }
        }
        cv::rectangle(page, {30 * unit, 50 * unit}, {330 * unit, 430 * unit}, 30, unit);
        cv::line(page, {90 * unit, 50 * unit}, {90 * unit, 430 * unit}, 195, 2 * unit);
        cv::putText(page, "ABC", {95 * unit, 150 * unit}, cv::FONT_HERSHEY_SIMPLEX, unit, 45,
                    2 * unit);
        const auto original = page.clone();
        for (bool horizontal : {false, true}) {
            cv::Mat image = horizontal ? cv::Mat(page.t()) : page;
            cv::Mat truth = horizontal ? cv::Mat(expected.t()) : expected;
            const auto bands = detect(image, dpi);
            ASSERT_FALSE(bands.empty());
            for (const auto& band : bands) {
                EXPECT_EQ(band.orientation,
                          horizontal ? Orientation::horizontal : Orientation::vertical);
                EXPECT_GE(band.strength, 50);
            }
            const auto actual = mask(bands, cv::Rect({}, image.size()));
            const int intersection = cv::countNonZero(actual & truth);
            EXPECT_GE(intersection, 0.94 * cv::countNonZero(actual | truth));
            const cv::Mat vertical = horizontal ? cv::Mat(actual.t()) : actual;
            EXPECT_EQ(vertical.at<uchar>(143 * unit, 117 * unit), 255);
            EXPECT_EQ(vertical.at<uchar>(290 * unit, 117 * unit), 0);
        }
        EXPECT_EQ(cv::countNonZero(page != original), 0);
    }
}

TEST(ScanArtifacts, RejectsRulesUnderlinesAlignedStemsShadingAndFaintPrint) {
    cv::Mat page(900, 750, CV_8U, cv::Scalar(255));
    page.colRange(35, 40).setTo(10);
    page.colRange(55, 57).setTo(210);
    page.colRange(100, 145).setTo(185);
    // Antialiasing can produce a lighter shoulder even on a printed rule.
    page(cv::Rect(470, 48, 7, 804)).setTo(232);
    page(cv::Rect(471, 48, 5, 804)).setTo(185);
    page.rowRange(560, 610).setTo(222);
    cv::rectangle(page, {50, 60}, {690, 840}, 195, 5);
    cv::line(page, {375, 60}, {375, 840}, 195, 5);
    cv::line(page, {26, 132}, {697, 132}, 210, 4);
    for (int y = 90; y < page.rows; y += 42) {
        cv::putText(page, "IIII", {170, y}, cv::FONT_HERSHEY_SIMPLEX, 1, 202, 4);
    }
    EXPECT_TRUE(detect(page, 300).empty());
    EXPECT_TRUE(detect(page.t(), 300).empty());
}

TEST(ScanArtifacts, HandlesEmptyRegionsBlankPaperAndInsufficientEvidence) {
    EXPECT_TRUE(detect({}, 300).empty());
    EXPECT_TRUE(mask({}, {}).empty());
    const auto empty = mask({}, {50, 40, 90, 30});
    ASSERT_EQ(empty.size(), cv::Size(90, 30));
    EXPECT_EQ(cv::countNonZero(empty), 0);
    cv::Mat page(900, 720, CV_8U, cv::Scalar(250));
    EXPECT_TRUE(detect(page, 300).empty());
    page.colRange(125, 131).setTo(242);
    page(cv::Rect(450, 0, 8, 320)).setTo(184);
    EXPECT_TRUE(detect(page, 300).empty());
    EXPECT_TRUE(detect(page(cv::Rect(423, 0, 90, 70)), 300).empty());
}
} // namespace
