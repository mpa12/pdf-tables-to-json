#include "ocr/orientation_samples.h"
#include "ocr/text_axis.h"
#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <opencv2/imgproc.hpp>

namespace {
using namespace parsing;
using namespace text_layer_pdf;
using image::QuarterTurn;
using testing::ElementsAre;

// Draw letters with varying heights on a common baseline, without font dependencies.
void letters(cv::Mat crop, cv::Point origin, int count) {
    for (int i = 0; i < count; ++i) {
        const int offset = i % 2 ? 4 : 0;
        const cv::Rect box(origin.x + 14 * i, origin.y + offset, 10, 18 - offset);
        crop(box).setTo(0);
        crop(box + cv::Point(2, 2) - cv::Size(4, 4)).setTo(255);
    }
}

std::vector<OrientationSample> select_crop(const cv::Mat& binary, const cv::Mat& gray, int dpi) {
    tables_to_json::GridCell cell;
    cell.interior = {0, 0, gray.cols, gray.rows};
    return orientation_samples({cell}, binary, gray, dpi);
}

TEST(TextAxis, NarrowUprightAndWideSidewaysCropsSwapOnlyOnOddTurns) {
    cv::Mat source(180, 72, CV_8U, cv::Scalar(255));
    letters(source, {9, 70}, 4);
    for (auto turn : {QuarterTurn::identity, QuarterTurn::clockwise, QuarterTurn::half,
                      QuarterTurn::counterclockwise}) {
        SCOPED_TRACE(static_cast<int>(turn));
        const auto crop = image::turn_image(source, turn);
        const auto selected = select_crop(crop, crop, 300);
        ASSERT_EQ(selected.size(), 1u);
        const bool horizontal = turn == QuarterTurn::identity || turn == QuarterTurn::half;
        const auto& hint = selected.front().hint;
        EXPECT_EQ(hint.axis, horizontal ? TextAxis::Horizontal : TextAxis::Vertical);
        EXPECT_EQ(hint.components, 4u);
        EXPECT_EQ(hint.horizontal_centers, horizontal ? 2u : 0u);
        EXPECT_EQ(hint.vertical_centers, horizontal ? 0u : 2u);
    }
}

TEST(TextAxis, ParallelLinesSurviveBorderRemnantsAndNoiseInSharedViews) {
    cv::Mat page(150, 200, CV_8U, cv::Scalar(255));
    auto crop = page(cv::Rect(5, 20, 120, 110));
    for (int y : {10, 42, 74}) letters(crop, {12, y}, 6);
    crop.col(1).setTo(0);
    crop.row(0).setTo(0);
    for (int x = 5; x < 115; x += 5) crop.at<uchar>(101, x) = 0;
    const auto original = page.clone();
    const auto samples = select_crop(crop, crop, 300);
    ASSERT_EQ(samples.size(), 1u);
    EXPECT_EQ(samples[0].hint.axis, TextAxis::Horizontal);
    EXPECT_EQ(samples[0].hint.horizontal_centers, 12u);
    EXPECT_EQ(samples[0].hint.vertical_centers, 0u);
    EXPECT_EQ(cv::norm(original, page, cv::NORM_INF), 0);
    const auto turned = image::turn_image(crop, QuarterTurn::counterclockwise);
    const auto vertical = select_crop(turned, turned, 300);
    ASSERT_EQ(vertical.size(), 1u);
    EXPECT_EQ(vertical.front().hint.axis, TextAxis::Vertical);
}

TEST(TextAxis, UsesTheSamePaleComponentsAsSelectionAtDifferentResolutions) {
    cv::Mat source(50, 100, CV_8U, cv::Scalar(255));
    letters(source, {10, 10}, 5);
    source.setTo(235, source == 0);
    for (int dpi : {150, 300, 600}) {
        SCOPED_TRACE(dpi);
        cv::Mat gray;
        cv::resize(source, gray, {}, dpi / 300., dpi / 300., cv::INTER_NEAREST);
        const cv::Mat binary(gray.size(), CV_8U, cv::Scalar(255));
        const auto before = gray.clone();
        const auto samples = select_crop(binary, gray, dpi);
        ASSERT_EQ(samples.size(), 1u);
        EXPECT_EQ(samples[0].hint.axis, TextAxis::Horizontal);
        EXPECT_EQ(cv::norm(before, gray, cv::NORM_INF), 0);
        EXPECT_EQ(cv::countNonZero(binary != 255), 0);
    }
}

TEST(TextAxis, BlanksTinyFragmentsAndLoneMarksCannotSupplyAnAxis) {
    cv::Mat crop(50, 120, CV_8U, cv::Scalar(255));
    EXPECT_TRUE(select_crop(crop, crop, 300).empty());
    for (int x = 10; x < 100; x += 8) crop(cv::Rect(x, 32, 4, 5)).setTo(0);
    EXPECT_TRUE(select_crop(crop, crop, 300).empty());
    letters(crop, {5, 6}, 1);
    EXPECT_TRUE(select_crop(crop, crop, 300).empty());
    EXPECT_EQ(estimate_text_axis({}).axis, TextAxis::Unknown);
    EXPECT_EQ(estimate_text_axis({{5, 6, 10, 18}}).axis, TextAxis::Unknown);
}

TEST(TextAxis, KeepsSparseOrPoorlyAlignedSamplesForAllFourTurns) {
    cv::Mat crop(64, 130, CV_8U, cv::Scalar(255));
    letters(crop, {5, 6}, 2);
    const auto pair = select_crop(crop, crop, 300);
    ASSERT_EQ(pair.size(), 1u);
    EXPECT_EQ(pair.front().hint.axis, TextAxis::Unknown);
    letters(crop, {33, 18}, 1);
    letters(crop, {90, 6}, 2);
    const auto scattered = select_crop(crop, crop, 300);
    ASSERT_EQ(scattered.size(), 1u);
    EXPECT_EQ(scattered.front().hint.axis, TextAxis::Unknown);
}

TEST(TextAxis, ConflictingRunsRemainUnknownEvenWithAModestLead) {
    for (int length : {5, 6, 7}) {
        SCOPED_TRACE(length);
        cv::Mat crop(100, 230, CV_8U, cv::Scalar(255));
        letters(crop, {8, 34}, length);
        cv::Mat run(40, 90, CV_8U, cv::Scalar(255));
        letters(run, {8, 10}, 5);
        image::turn_image(run, QuarterTurn::clockwise).copyTo(crop(cv::Rect(130, 5, 40, 90)));
        const auto samples = select_crop(crop, crop, 300);
        ASSERT_EQ(samples.size(), 1u);
        const auto& hint = samples.front().hint;
        EXPECT_EQ(hint.horizontal_centers, static_cast<size_t>(length - 2));
        EXPECT_EQ(hint.vertical_centers, 3u);
        EXPECT_EQ(hint.axis, TextAxis::Unknown);
    }
}

TEST(TextAxis, PreferredPairsLeaveTheOtherPairAvailableExactlyOnce) {
    using T = QuarterTurn;
    const auto horizontal = axis_candidates(TextAxis::Horizontal);
    EXPECT_EQ(horizontal.initial_count, 2u);
    EXPECT_THAT(horizontal.turns,
                ElementsAre(T::identity, T::half, T::clockwise, T::counterclockwise));
    const auto vertical = axis_candidates(TextAxis::Vertical);
    EXPECT_EQ(vertical.initial_count, 2u);
    EXPECT_THAT(vertical.turns,
                ElementsAre(T::clockwise, T::counterclockwise, T::identity, T::half));
    const auto unknown = axis_candidates(TextAxis::Unknown);
    EXPECT_EQ(unknown.initial_count, 4u);
    EXPECT_THAT(unknown.turns,
                ElementsAre(T::identity, T::clockwise, T::half, T::counterclockwise));
}
} // namespace
