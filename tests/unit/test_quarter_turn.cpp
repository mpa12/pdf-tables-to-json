#include "image/quarter_turn.h"
#include <gtest/gtest.h>

namespace {
using namespace parsing::image;
constexpr QuarterTurn turns[] = {QuarterTurn::identity, QuarterTurn::clockwise, QuarterTurn::half,
                                 QuarterTurn::counterclockwise};

TEST(QuarterTurn, MapsEveryLabelAndCornerInTheSpecifiedDirection) {
    const cv::Mat source = (cv::Mat_<uchar>(2, 3) << 1, 2, 3, 4, 5, 6);
    const struct {
        QuarterTurn turn;
        cv::Mat expected;
    } cases[] = {{QuarterTurn::identity, source.clone()},
                 {QuarterTurn::clockwise, (cv::Mat_<uchar>(3, 2) << 4, 1, 5, 2, 6, 3)},
                 {QuarterTurn::half, (cv::Mat_<uchar>(2, 3) << 6, 5, 4, 3, 2, 1)},
                 {QuarterTurn::counterclockwise, (cv::Mat_<uchar>(3, 2) << 3, 6, 2, 5, 1, 4)}};
    for (const auto& [turn, expected] : cases) {
        SCOPED_TRACE(static_cast<int>(turn));
        const auto result = turn_image(source, turn);
        ASSERT_EQ(result.size(), expected.size());
        EXPECT_EQ(turned_size(source.size(), turn), expected.size());
        ASSERT_EQ(result.type(), source.type());
        EXPECT_EQ(cv::norm(result, expected, cv::NORM_INF), 0);
        for (int y = 0; y < source.rows; ++y) {
            for (int x = 0; x < source.cols; ++x) {
                const cv::Point pixel(x, y);
                const auto mapped = turn_pixel(pixel, source.size(), turn);
                ASSERT_TRUE(cv::Rect({}, expected.size()).contains(mapped));
                EXPECT_EQ(expected.at<uchar>(mapped), source.at<uchar>(pixel));
                EXPECT_EQ(turn_pixel(mapped, expected.size(), inverse(turn)), pixel);
            }
        }
    }
}

TEST(QuarterTurn, PreservesTheParentAndOnlySharesAnUprightCrop) {
    cv::Mat page(7, 9, CV_8UC3, cv::Scalar(10, 20, 30));
    auto crop = page(cv::Rect(2, 1, 5, 3));
    ASSERT_FALSE(crop.isContinuous());
    crop.at<cv::Vec3b>(2, 4) = {7, 128, 255};
    const auto original = page.clone();
    for (const auto turn : turns) {
        SCOPED_TRACE(static_cast<int>(turn));
        const auto result = turn_image(crop, turn);
        EXPECT_EQ(result.data == crop.data, turn == QuarterTurn::identity);
        ASSERT_EQ(result.type(), CV_8UC3);
        ASSERT_EQ(result.size(), turned_size(crop.size(), turn));
        EXPECT_EQ(result.at<cv::Vec3b>(turn_pixel({4, 2}, crop.size(), turn)),
                  cv::Vec3b(7, 128, 255));
        EXPECT_EQ(cv::norm(page, original, cv::NORM_INF), 0);
    }
}

TEST(QuarterTurn, KeepsEmptyInputsEmpty) {
    for (const auto turn : turns) {
        EXPECT_TRUE(turn_image({}, turn).empty());
        const cv::Mat empty(0, 3, CV_8UC3);
        const auto result = turn_image(empty, turn);
        EXPECT_TRUE(result.empty());
        EXPECT_EQ(result.type(), empty.type());
        EXPECT_EQ(result.size(), turned_size(empty.size(), turn));
    }
}

TEST(QuarterTurn, RestoresEveryBitAfterAFullRevolution) {
    const cv::Mat source = (cv::Mat_<ushort>(1, 4) << 0, 17, 256, 65535);
    for (const auto turn :
         {QuarterTurn::clockwise, QuarterTurn::counterclockwise, QuarterTurn::half}) {
        auto result = source;
        const int steps = turn == QuarterTurn::half ? 2 : 4;
        for (int i = 0; i < steps; ++i) result = turn_image(result, turn);
        ASSERT_EQ(result.type(), source.type());
        ASSERT_EQ(result.size(), source.size());
        EXPECT_EQ(cv::norm(result, source, cv::NORM_INF), 0);
    }
}

TEST(QuarterTurn, HalfOpenRectanglesCoverExactlyTheTurnedInk) {
    const cv::Size size(6, 4);
    for (const auto turn : turns) {
        SCOPED_TRACE(static_cast<int>(turn));
        for (const cv::Rect box : {cv::Rect({}, size), cv::Rect(4, 1, 2, 3), cv::Rect(0, 0, 1, 4),
                                   cv::Rect(1, 1, 3, 2), cv::Rect(5, 3, 1, 1)}) {
            SCOPED_TRACE(box);
            cv::Mat mask = cv::Mat::zeros(size, CV_8UC1);
            mask(box).setTo(255);
            const auto ink = turn_image(mask, turn);
            const auto mapped = turn_rect(box, size, turn);
            ASSERT_EQ(mapped & cv::Rect({}, ink.size()), mapped);
            ASSERT_EQ(mapped.area(), box.area());
            EXPECT_EQ(cv::countNonZero(ink(mapped)), box.area());
            EXPECT_EQ(turn_rect(mapped, ink.size(), inverse(turn)), box);
        }
    }
}

TEST(QuarterTurn, UsesContinuousBoundariesAndFractionalFrameExtentsForWords) {
    const cv::Size2d frame(50.75, 30.25);
    const cv::Rect2d word(1.25, 2.5, 7.125, 3.75);
    const struct {
        QuarterTurn turn;
        cv::Point2d origin;
        cv::Rect2d expected;
    } cases[] = {{QuarterTurn::identity, {0, 0}, word},
                 {QuarterTurn::clockwise, {30.25, 0}, {24, 1.25, 3.75, 7.125}},
                 {QuarterTurn::half, {50.75, 30.25}, {42.375, 24, 7.125, 3.75}},
                 {QuarterTurn::counterclockwise, {0, 50.75}, {2.5, 42.375, 3.75, 7.125}}};
    for (const auto& [turn, origin, expected] : cases) {
        SCOPED_TRACE(static_cast<int>(turn));
        const auto size = turned_size(frame, turn);
        EXPECT_EQ(turn_point({}, frame, turn), origin);
        EXPECT_EQ(turn_point(origin, size, inverse(turn)), cv::Point2d());
        const auto mapped = turn_box(word, frame, turn);
        EXPECT_EQ(mapped, expected);
        EXPECT_EQ(turn_box(mapped, size, inverse(turn)), word);
    }
}
} // namespace
