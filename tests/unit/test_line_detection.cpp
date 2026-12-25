#include <gtest/gtest.h>
#include "image/line_detection.h"
#include <opencv2/imgproc.hpp>

TEST(LineDetection, HonorsLengthThresholdBoundaries) {
    const cv::Mat blank(1000, 800, CV_8UC3, cv::Scalar(255, 255, 255));
    for (double fraction : {0.1, 0.3}) {
        SCOPED_TRACE(::testing::Message() << "fraction=" << fraction);
        for (bool horizontal : {true, false}) {
            SCOPED_TRACE(::testing::Message() << "horizontal=" << horizontal);
            const int boundary =
                static_cast<int>((horizontal ? blank.cols : blank.rows) * fraction);
            for (int length : {boundary - 1, boundary, boundary + 1}) {
                SCOPED_TRACE(::testing::Message() << "length=" << length);
                cv::Mat page = blank.clone();
                const cv::Rect rule(100, 100, horizontal ? length : 3, horizontal ? 3 : length);
                page(rule).setTo(cv::Scalar(0, 0, 0));
                for (bool inclusive : {false, true}) {
                    SCOPED_TRACE(::testing::Message() << "inclusive=" << inclusive);
                    const auto found = line_detection::detect(page, {fraction, inclusive});
                    const bool expected = inclusive ? length >= boundary : length > boundary;
                    EXPECT_EQ(!found.segments.empty(), expected)
                        << "Shared geometry threshold failed";
                    EXPECT_EQ((cv::countNonZero(line_detection::rasterize(found, page.size())) > 0),
                              expected)
                        << "Shared mask threshold failed";
                }
            }
        }
    }
}

TEST(LineDetection, FindsInclinedCenterlinesAndThickness) {
    const cv::Mat blank(1000, 800, CV_8UC3, cv::Scalar(255, 255, 255));
    for (bool horizontal : {true, false}) {
        SCOPED_TRACE(::testing::Message() << "horizontal=" << horizontal);
        for (int sign : {-1, 1}) {
            SCOPED_TRACE(::testing::Message() << "sign=" << sign);
            for (int thickness : {1, 3, 9}) {
                SCOPED_TRACE(::testing::Message() << "thickness=" << thickness);
                cv::Mat page = blank.clone();
                const cv::Point a = horizontal ? cv::Point(100, 450) : cv::Point(350, 100);
                const cv::Point b = horizontal ? cv::Point(700, 450 + sign * 150)
                                               : cv::Point(350 + sign * 150, 850);
                cv::line(page, a, b, {0, 0, 0}, thickness, cv::LINE_AA);
                cv::rectangle(page, {20, 20, 8, 12}, {0, 0, 0}, cv::FILLED);
                const auto found = line_detection::detect(page, {0.1, false});
                ASSERT_FALSE(found.segments.empty()) << "Inclined rule missing";
                ASSERT_EQ(found.segments.size(), 1u)
                    << "Opposite boundaries must form one centerline";
                const auto& segment = found.segments.front();
                const cv::Point2f tangent = cv::Point2f(b - a);
                const double length = cv::norm(tangent);
                for (int endpoint : {0, 2}) {
                    SCOPED_TRACE(::testing::Message() << "endpoint=" << endpoint);
                    const cv::Point2f d(segment.endpoints[endpoint] - a.x,
                                        segment.endpoints[endpoint + 1] - a.y);
                    EXPECT_LT(std::abs(d.x * tangent.y - d.y * tangent.x) / length, 1.0)
                        << "Endpoints must lie on the rule centerline";
                }
                // Measure actual thresholded support independently by area /
                // length: AA and cv::line's odd-width convention make the
                // nominal drawing parameter an inaccurate width reference.
                cv::Mat gray, ink;
                cv::cvtColor(page, gray, cv::COLOR_BGR2GRAY);
                cv::threshold(gray, ink, 200, 255, cv::THRESH_BINARY_INV);
                ink(cv::Rect(20, 20, 8, 12)).setTo(0);
                const double measured_width = cv::countNonZero(ink) / length;
                EXPECT_LT(std::abs(segment.thickness - measured_width), 0.8)
                    << "Average normal thickness differs from actual ink width";
                const auto mask = line_detection::rasterize(found, page.size());
                EXPECT_TRUE((mask.at<uchar>(25, 25) == 0)) << "Unrelated mark included";
            }
        }
    }
}

TEST(LineDetection, ExcludesShortCrossingStrokes) {
    const cv::Mat blank(1000, 800, CV_8UC3, cv::Scalar(255, 255, 255));
    // Short crossing strokes must not become part of a qualifying inclined rule.
    for (int crossing_x : {300, 400}) {
        SCOPED_TRACE(::testing::Message() << "crossing_x=" << crossing_x);
        cv::Mat page = blank.clone();
        cv::line(page, {100, 400}, {700, 520}, {0, 0, 0}, 5);
        const int crossing_y = 400 + (crossing_x - 100) / 5;
        cv::line(page, {crossing_x - 10, crossing_y + 50}, {crossing_x + 10, crossing_y - 50},
                 {0, 0, 0}, 5);
        const auto found = line_detection::detect(page, {0.3, true});
        ASSERT_FALSE(found.segments.empty()) << "Long inclined rule missing at crossing";
        for (const auto& segment : found.segments)
            EXPECT_TRUE((segment.thickness > 5.0 && segment.thickness < 8.0))
                << "Crossing outlier must not inflate average rule thickness";
        const auto mask = line_detection::rasterize(found, page.size());
        EXPECT_TRUE((mask.at<uchar>(500, 600) != 0)) << "Long rule must be in mask";
        EXPECT_TRUE((mask.at<uchar>(crossing_y + 40, crossing_x - 8) == 0))
            << "Short crossing stroke must not be included in mask";
        EXPECT_TRUE((mask.at<uchar>(crossing_y - 40, crossing_x + 8) == 0))
            << "Short crossing stroke must not be included in mask";
    }
}

TEST(LineDetection, RepresentsAxisRulesByOneCenterline) {
    const cv::Mat blank(1000, 800, CV_8UC3, cv::Scalar(255, 255, 255));
    // A rectangle is represented by two endpoints and its actual width,
    // never by two independent boundary segments.
    for (bool horizontal : {true, false}) {
        SCOPED_TRACE(::testing::Message() << "horizontal=" << horizontal);
        cv::Mat page = blank.clone();
        page(horizontal ? cv::Rect(100, 200, 400, 6) : cv::Rect(200, 100, 6, 400))
            .setTo(cv::Scalar(0, 0, 0));
        const auto found = line_detection::detect(page, {0.1, true});
        ASSERT_EQ(found.segments.size(), 1u) << "Axis rule must have one segment";
        const auto& line = found.segments.front();
        EXPECT_EQ(line.thickness, 6) << "Axis average thickness must be six pixels";
        EXPECT_EQ(line.endpoints, (horizontal ? cv::Vec4f(100, 202.5, 499, 202.5)
                                              : cv::Vec4f(202.5, 100, 202.5, 499)))
            << "Axis endpoints must describe the central axis";
        EXPECT_EQ(cv::countNonZero(line_detection::rasterize(found, page.size())), 2400)
            << "Geometry rasterization must not dilate axis rule";
    }
}

TEST(LineDetection, KeepsNearbyParallelRulesDistinct) {
    const cv::Mat blank(1000, 800, CV_8UC3, cv::Scalar(255, 255, 255));
    for (bool inclined : {false, true}) {
        SCOPED_TRACE(::testing::Message() << "inclined=" << inclined);
        cv::Mat page = blank.clone();
        for (int offset : {0, 12})
            cv::line(page, {100, 300 + offset}, {700, 300 + offset + (inclined ? 120 : 0)},
                     {0, 0, 0}, 3);
        // Bridge is too short to qualify and must not merge the parallel rules.
        if (!inclined) cv::line(page, {400, 300}, {400, 312}, {0, 0, 0}, 1);
        const auto found = line_detection::detect(page, {0.1, true});
        EXPECT_EQ(found.segments.size(), 2) << "Nearby parallel rules must stay distinct";
        const auto mask = line_detection::rasterize(found, page.size());
        EXPECT_TRUE((mask.at<uchar>(306 + (inclined ? 60 : 0), 400) == 0))
            << "Gap or short bridge must not become line thickness";
    }
}

TEST(LineDetection, DoesNotHighlightNeighboringText) {
    const cv::Mat blank(1000, 800, CV_8UC3, cv::Scalar(255, 255, 255));
    // Nearby text-like strokes, even when touching the rule, must not
    // expand its width or be copied into the geometric highlight.
    {
        cv::Mat page = blank.clone();
        page(cv::Rect(100, 300, 600, 4)).setTo(cv::Scalar(0, 0, 0));
        cv::line(page, {350, 290}, {350, 300}, {0, 0, 0}, 1);
        page(cv::Rect(400, 305, 8, 10)).setTo(cv::Scalar(0, 0, 0));
        const auto found = line_detection::detect(page, {0.1, true});
        ASSERT_EQ(found.segments.size(), 1u);
        EXPECT_EQ(found.segments.front().thickness, 4)
            << "Touching short stroke must not change rule geometry";
        cv::Mat highlighted = page.clone();
        line_detection::draw(highlighted, found, cv::Scalar(0, 0, 255));
        EXPECT_TRUE((highlighted.at<cv::Vec3b>(295, 350) == cv::Vec3b(0, 0, 0) &&
                     highlighted.at<cv::Vec3b>(305, 402) == cv::Vec3b(0, 0, 0)))
            << "Neighboring text-like marks must retain original color";
        EXPECT_TRUE((highlighted.at<cv::Vec3b>(301, 500) == cv::Vec3b(0, 0, 255)))
            << "Geometry drawing must highlight the rule center";
    }
}

TEST(LineDetection, RejectsShortInclinedRules) {
    const cv::Mat blank(1000, 800, CV_8UC3, cv::Scalar(255, 255, 255));
    cv::Mat short_rule = blank.clone();
    cv::line(short_rule, {100, 100}, {150, 115}, {0, 0, 0}, 3);
    EXPECT_TRUE((line_detection::detect(short_rule, {0.1, true}).segments.empty()))
        << "Short inclined rule must be rejected";
}

TEST(LineDetection, PreservesPixelCentersAndBothEdgesForWidthsOneThroughTwenty) {
    for (bool horizontal : {true, false}) {
        for (int width = 1; width <= 20; ++width) {
            SCOPED_TRACE(::testing::Message() << horizontal << ": " << width);
            cv::Mat page(240, 240, CV_8UC3, cv::Scalar::all(255));
            const auto rect =
                horizontal ? cv::Rect(25, 70, 180, width) : cv::Rect(70, 25, width, 180);
            page(rect).setTo(cv::Scalar::all(0));
            const auto lines = line_detection::detect(page, {0.4, true});
            ASSERT_EQ(lines.segments.size(), 1u);
            const auto& line = lines.segments.front();
            const int axis = horizontal ? 1 : 0;
            EXPECT_EQ(line.thickness, width);
            EXPECT_EQ(line.endpoints[axis], 70 + (width - 1) * 0.5);
            EXPECT_EQ(line.endpoints[axis + 2], line.endpoints[axis]);
            cv::Mat expected = cv::Mat::zeros(page.size(), CV_8U);
            expected(rect).setTo(255);
            EXPECT_EQ(cv::countNonZero(line_detection::rasterize(lines, page.size()) != expected),
                      0);
        }
    }
}

TEST(LineDetection, DistinguishesEmptyInputFromBlankPage) {
    EXPECT_THROW(line_detection::detect(cv::Mat(), {0.1, true}), std::invalid_argument);
    const cv::Mat page(120, 160, CV_8UC3, cv::Scalar::all(255));
    EXPECT_TRUE(line_detection::detect(page, {0.1, true}).segments.empty());
}
