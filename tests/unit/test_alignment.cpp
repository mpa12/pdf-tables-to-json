#include <gtest/gtest.h>
#include "pdf/rotate_pdf.h"
using namespace parsing::rotate_pdf;

TEST(Alignment, SkipsBlankPages) {
    cv::Mat blank(1000, 800, CV_8UC3, cv::Scalar(255, 255, 255));
    EXPECT_TRUE((!find_alignment(blank))) << "Blank page must be skipped";
}

TEST(Alignment, SkipsShortLines) {
    cv::Mat blank(1000, 800, CV_8UC3, cv::Scalar(255, 255, 255));
    cv::Mat short_line = blank.clone();
    cv::line(short_line, {100, 500}, {150, 500}, {0, 0, 0}, 3);
    EXPECT_TRUE((!find_alignment(short_line))) << "Short line must be skipped";
}

TEST(Alignment, CorrectsLongLinesWithoutCropping) {
    cv::Mat blank(1000, 800, CV_8UC3, cv::Scalar(255, 255, 255));
    for (bool vertical : {false, true}) {
        SCOPED_TRACE(::testing::Message() << "vertical=" << vertical);
        for (double angle : {-20.0, -7.0, 0.0, 9.0, 25.0}) {
            SCOPED_TRACE(::testing::Message() << "angle=" << angle);
            cv::Mat page = blank.clone();
            cv::line(page, vertical ? cv::Point(400, 150) : cv::Point(100, 500),
                     vertical ? cv::Point(400, 850) : cv::Point(700, 500), {0, 0, 0}, 3);
            cv::Mat skewed = rotate_image(page, angle);
            auto found = find_alignment(skewed);
            ASSERT_TRUE(found.has_value()) << "Long line must be detected";
            EXPECT_LT(std::abs(found->angle + angle), 0.2) << "Wrong correction angle";
            cv::Mat corrected = rotate_image(skewed, found->angle);
            auto aligned = find_alignment(corrected);
            ASSERT_TRUE(aligned.has_value());
            EXPECT_LT(std::abs(aligned->angle), 0.2) << "Line remains skewed";
            EXPECT_TRUE((corrected.at<cv::Vec3b>(0, 0) == cv::Vec3b(255, 255, 255)))
                << "Rotation borders must be white";
            EXPECT_TRUE((corrected.cols >= skewed.cols && corrected.rows >= skewed.rows))
                << "Rotation must not crop the page";
        }
    }
}

TEST(Alignment, KeepsShallowRulesAndNeighboringAxisVotes) {
    cv::Mat blank(1000, 800, CV_8UC3, cv::Scalar(255, 255, 255));
    for (bool vertical : {false, true})
        for (int thickness : {1, 3, 9}) {
            SCOPED_TRACE(::testing::Message() << "thickness=" << thickness);
            for (double angle : {-5.0, -3.0, -1.0, 1.0, 3.0, 5.0}) {
                SCOPED_TRACE(::testing::Message() << "angle=" << angle);
                cv::Mat page = blank.clone();
                cv::line(page, vertical ? cv::Point(400, 150) : cv::Point(100, 500),
                         vertical ? cv::Point(400, 850) : cv::Point(700, 500), {0, 0, 0},
                         thickness);
                auto skewed = rotate_image(page, angle);
                auto found = find_alignment(skewed);
                ASSERT_TRUE(found.has_value());
                EXPECT_LT(std::abs(found->angle + angle), 0.2)
                    << "Shallow thick rule must not be outvoted by axis fragments";
                // A genuine nearby axis rule still gets its own vote.
                cv::line(skewed, vertical ? cv::Point(350, 150) : cv::Point(100, 450),
                         vertical ? cv::Point(350, 850) : cv::Point(700, 450), {0, 0, 0}, 3);
                const auto geometry = line_detection::detect(skewed, {0.1, false});
                int axis = 0;
                for (const auto& segment : geometry.segments) axis += segment.angle == 0;
                EXPECT_EQ(axis, 1) << "Genuine neighboring axis rule must survive reconciliation";
            }
        }
}

TEST(Alignment, AveragesMajorityRatherThanLongestLine) {
    for (bool vertical : {false, true}) {
        SCOPED_TRACE(::testing::Message() << "vertical=" << vertical);
        cv::Mat page(1000, 1000, CV_8UC3, cv::Scalar(255, 255, 255));
        for (int i = 0; i < 3; ++i) {
            const int rise = static_cast<int>(std::lround(400 * std::tan(i * 5.0 * CV_PI / 180.0)));
            cv::line(page, {100, 100 + i * 200}, {500, 100 + i * 200 + rise}, {0, 0, 0}, 3);
        }
        cv::line(page, {900, 50}, {900, 950}, {0, 0, 0}, 3);
        if (vertical) {
            cv::Mat transposed;
            cv::transpose(page, transposed);
            page = transposed;
        }
        const auto found = find_alignment(page);
        ASSERT_TRUE(found.has_value()) << "Majority group must be detected";
        EXPECT_LT(std::abs(found->angle - (vertical ? -5.0 : 5.0)), 0.2)
            << "Correction must average the majority group, not use the longest line";
    }
}

TEST(Alignment, RetainsScannedShallowTableSlopes) {
    // Real scans produce changing-width scanline runs that extend past
    // LSD fragments at table crossings. They must not become zero votes.
    for (bool vertical : {false, true})
        for (int width : {1, 5, 11}) {
            SCOPED_TRACE(::testing::Message() << "width=" << width);
            for (double angle : {-1.0, -0.15, 0.15, 1.0}) {
                SCOPED_TRACE(::testing::Message() << "angle=" << angle);
                cv::Mat page(1400, 1200, CV_8UC3, cv::Scalar(255, 255, 255));
                for (int y = 150; y <= 1250; y += 100)
                    cv::line(page, {80, y}, {1120, y}, {0, 0, 0}, width);
                for (int x : {80, 320, 650, 900, 1120})
                    cv::line(page, {x, 150}, {x, 1250}, {0, 0, 0}, width);
                if (vertical) cv::transpose(page, page);
                auto skewed = rotate_image(page, angle);
                auto found = find_alignment(skewed);
                ASSERT_TRUE(found.has_value());
                EXPECT_LT(std::abs(found->angle + angle), 0.1)
                    << "Scanned shallow table rules must retain their source slope";
            }
        }
}

TEST(Alignment, PreservesGenuineAxisVotes) {
    for (bool vertical : {false, true}) {
        SCOPED_TRACE(::testing::Message() << "vertical=" << vertical);
        cv::Mat page(1000, 1000, CV_8UC3, cv::Scalar(255, 255, 255));
        cv::line(page, {100, 150}, {850, 150}, {0, 0, 0}, 5);
        cv::line(page, {100, 160}, {850, 160}, {0, 0, 0}, 5);
        cv::line(page, {100, 400}, {850, 426}, {0, 0, 0}, 5);
        if (vertical) cv::transpose(page, page);
        auto found = find_alignment(page);
        const double expected = std::atan2(26., 750.) * 180 / CV_PI / 3;
        ASSERT_TRUE(found.has_value());
        EXPECT_LT(std::abs(found->angle - (vertical ? -expected : expected)), 0.1)
            << "Two genuine nearby axis rules and inclined rule get equal votes";
        cv::Mat axis(1000, 1000, CV_8UC3, cv::Scalar(255, 255, 255));
        for (int y : {200, 400, 600}) cv::line(axis, {100, y}, {850, y}, {0, 0, 0}, 5);
        if (vertical) cv::transpose(axis, axis);
        found = find_alignment(axis);
        ASSERT_TRUE(found.has_value());
        EXPECT_LT(std::abs(found->angle), 0.001)
            << "Genuine horizontal and vertical zero slopes must survive";
    }
}
