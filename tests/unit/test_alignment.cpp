#include <gtest/gtest.h>
#include "pdf/pdf_deskew.h"
using namespace parsing::rotate_pdf;

TEST(Alignment, RotatesFractionalWordEdgesAboutThePageCenterInBothDirections) {
    // The 3:4:5 triangle gives sin = 0.6 and cos = 0.8. Relative to the page
    // center (5.5, 5), x spans [1.25, 3.75] and y spans [-2.5, -1.25].
    const double angle = std::atan2(3.0, 4.0) * 180 / CV_PI;
    const cv::Rect2d word(6.75, 2.5, 2.5, 1.25);
    for (int direction : {-1, 1}) {
        SCOPED_TRACE(direction);
        const auto transform = rotation({11, 10}, direction * angle);
        ASSERT_EQ(transform.size, cv::Size(15, 15));
        const auto box = transform.bounds(word);
        EXPECT_NEAR(box.x, direction > 0 ? 7.0 : 9.25, 1e-12);
        EXPECT_NEAR(box.y, direction > 0 ? 3.25 : 6.25, 1e-12);
        EXPECT_NEAR(box.width, 2.75, 1e-12);
        EXPECT_NEAR(box.height, 2.5, 1e-12);
    }
}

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

namespace {
cv::Mat ruled_page(cv::Size size) {
    cv::Mat page(size, CV_8UC3, cv::Scalar::all(255));
    for (int i : {1, 2, 3}) {
        const int x = size.width * i / 4, y = size.height * i / 4;
        cv::line(page, {x, size.height / 4}, {x, 3 * size.height / 4}, {}, 3);
        cv::line(page, {size.width / 4, y}, {3 * size.width / 4, y}, {}, 3);
    }
    return page;
}
} // namespace

TEST(TableAlignment, UsesOnlyTheGridOnAnOtherwiseUprightPage) {
    for (cv::Size size : {cv::Size(1000, 1400), cv::Size(1600, 960)}) {
        for (double angle : {-12., -0.4, 0.15, 2.}) {
            SCOPED_TRACE(testing::Message() << size << " angle=" << angle);
            auto page = rotate_image(ruled_page(size), angle);
            cv::line(page, {10, 50}, {size.width - 10, 50}, {}, 3);
            cv::line(page, {10, 65}, {size.width - 10, 180}, {}, 3);
            const auto found = find_table_alignment(page);
            ASSERT_TRUE(found);
            EXPECT_NEAR(found->angle, -angle, 0.08);
        }
    }
}

TEST(TableAlignment, RejectsIsolatedInkAndNegligibleSkew) {
    auto page = ruled_page({1200, 1000});
    EXPECT_FALSE(find_table_alignment(page));
    EXPECT_FALSE(find_table_alignment(rotate_image(page, 0.01)));
    cv::line(page, {40, 30}, {1150, 170}, {}, 4);
    EXPECT_FALSE(find_table_alignment(page));
    page.setTo(cv::Scalar::all(255));
    cv::line(page, {40, 30}, {1150, 170}, {}, 4);
    cv::circle(page, {450, 500}, 100, {}, 5);
    EXPECT_FALSE(find_table_alignment(page));
}

TEST(TableAlignment, RequiresAgreementBetweenComparableTables) {
    const auto table = ruled_page({1000, 800});
    for (double angle : {-1., 1.}) {
        cv::Mat page;
        cv::vconcat(rotate_image(table, 1.), rotate_image(table, angle), page);
        const auto found = find_table_alignment(page);
        if (angle < 0) {
            EXPECT_FALSE(found);
        } else {
            ASSERT_TRUE(found);
            EXPECT_NEAR(found->angle, -1., 0.08);
        }
    }
}

TEST(TableAlignment, RequiresCrossingsWhenOnlyOneAxisHasLongRules) {
    cv::Mat page(1400, 1000, CV_8UC3, cv::Scalar::all(255));
    for (int y = 300; y <= 1100; y += 160) cv::line(page, {100, y}, {900, y}, {}, 3);
    EXPECT_FALSE(find_table_alignment(rotate_image(page, 0.7)));
    for (int y = 300; y <= 1100; y += 160)
        for (int x : {100, 500, 900}) cv::line(page, {x, y}, {x, y + 100}, {}, 3);
    const auto found = find_table_alignment(rotate_image(page, 0.7));
    ASSERT_TRUE(found);
    EXPECT_NEAR(found->angle, -0.7, 0.08);
}

TEST(TableAlignment, GrayscaleAndReplicatedColorGiveIdenticalGeometry) {
    const auto color = rotate_image(ruled_page({1001, 795}), 1.5);
    cv::Mat gray;
    cv::cvtColor(color, gray, cv::COLOR_BGR2GRAY);
    const auto a = find_table_alignment(color), b = find_table_alignment(gray);
    ASSERT_TRUE(a);
    ASSERT_TRUE(b);
    EXPECT_DOUBLE_EQ(a->angle, b->angle);
    const auto mask = [](const cv::Mat& page) {
        return line_detection::rasterize(line_detection::detect(page, {0.02, true}), page.size());
    };
    EXPECT_EQ(cv::norm(mask(color), mask(gray), cv::NORM_INF), 0);
}
