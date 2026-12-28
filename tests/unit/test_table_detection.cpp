#include <gtest/gtest.h>
#include "tables/pdf_filter_table_pages.h"
using namespace parsing::detect_tables_pdf;

TEST(TableDetection, RejectsBlankPages) {

    cv::Mat blank(1000, 800, CV_8UC3, cv::Scalar(255, 255, 255));
    EXPECT_TRUE((!has_table(blank))) << "Blank page must not be a table";
}

TEST(TableDetection, DetectsClosedFrames) {
    cv::Mat blank(1000, 800, CV_8UC3, cv::Scalar(255, 255, 255));
    cv::Mat frame = blank.clone();
    cv::rectangle(frame, {100, 200}, {700, 800}, {0, 0, 0}, 3);
    EXPECT_TRUE((has_table(frame))) << "Closed rectangle must be a table";
}

TEST(TableDetection, DetectsGrids) {
    cv::Mat blank(1000, 800, CV_8UC3, cv::Scalar(255, 255, 255));
    cv::Mat frame = blank.clone();
    cv::rectangle(frame, {100, 200}, {700, 800}, {0, 0, 0}, 3);
    cv::Mat grid = frame.clone();
    cv::line(grid, {100, 500}, {700, 500}, {0, 0, 0}, 3);
    cv::line(grid, {400, 200}, {400, 800}, {0, 0, 0}, 3);
    EXPECT_TRUE((has_table(grid))) << "Grid must be a table";
}

TEST(TableDetection, DetectsInclinedFrames) {
    cv::Mat blank(1000, 800, CV_8UC3, cv::Scalar(255, 255, 255));
    cv::Mat frame = blank.clone();
    cv::rectangle(frame, {100, 200}, {700, 800}, {0, 0, 0}, 3);
    for (double angle : {-12.0, 12.0}) {
        SCOPED_TRACE(::testing::Message() << "angle=" << angle);
        cv::Mat rotated;
        const auto matrix = cv::getRotationMatrix2D({400, 500}, angle, 1);
        cv::warpAffine(frame, rotated, matrix, frame.size(), cv::INTER_LINEAR, cv::BORDER_CONSTANT,
                       cv::Scalar(255, 255, 255));
        EXPECT_TRUE((has_table(rotated))) << "Inclined rectangle must be a table";
    }
}

TEST(TableDetection, PreservesThinFrameTopology) {
    cv::Mat blank(1000, 800, CV_8UC3, cv::Scalar(255, 255, 255));
    for (double angle : {-12.0, -5.0, -3.0, -1.0, 1.0, 3.0, 5.0, 12.0}) {
        SCOPED_TRACE(::testing::Message() << "angle=" << angle);
        for (int gap : {0, 1, 2, 3, 10}) {
            SCOPED_TRACE(::testing::Message() << "gap=" << gap);
            cv::Mat thin = blank.clone();
            cv::rectangle(thin, {100, 200}, {700, 800}, {0, 0, 0}, 1);
            if (gap)
                cv::rectangle(thin, {98, 198}, {100 + gap, 200 + gap}, {255, 255, 255}, cv::FILLED);
            cv::Mat rotated, gray, ink;
            cv::warpAffine(thin, rotated, cv::getRotationMatrix2D({400, 500}, angle, 1),
                           thin.size(), cv::INTER_LINEAR, cv::BORDER_CONSTANT, {255, 255, 255});
            cv::cvtColor(rotated, gray, cv::COLOR_BGR2GRAY);
            cv::threshold(gray, ink, 200, 255, cv::THRESH_BINARY_INV);
            const auto closed = [](const cv::Mat& mask) {
                std::vector<std::vector<cv::Point>> contours;
                std::vector<cv::Vec4i> hierarchy;
                cv::findContours(mask, contours, hierarchy, cv::RETR_TREE, cv::CHAIN_APPROX_SIMPLE);
                return std::any_of(hierarchy.begin(), hierarchy.end(),
                                   [](const cv::Vec4i& h) { return h[3] >= 0; });
            };
            ASSERT_EQ(closed(ink), (gap == 0)) << "Thin frame fixture topology is incorrect";
            const auto geometry = line_detection::detect(rotated, {0.02, true});
            EXPECT_EQ(closed(line_detection::rasterize(geometry, thin.size())), (gap == 0))
                << "Geometry must preserve supported thin corners but not close broken corners";
            EXPECT_EQ(has_table(rotated), (gap == 0))
                << "Thin inclined frame classification failed";
        }
    }
}

TEST(TableDetection, RejectsOpenFrames) {
    cv::Mat blank(1000, 800, CV_8UC3, cv::Scalar(255, 255, 255));
    cv::Mat frame = blank.clone();
    cv::rectangle(frame, {100, 200}, {700, 800}, {0, 0, 0}, 3);
    cv::Mat open = frame.clone();
    cv::rectangle(open, {300, 180}, {500, 220}, {255, 255, 255}, cv::FILLED);
    EXPECT_TRUE((!has_table(open))) << "Open frame must not be a table";
}

TEST(TableDetection, RejectsDisconnectedLines) {
    cv::Mat blank(1000, 800, CV_8UC3, cv::Scalar(255, 255, 255));
    cv::Mat lines = blank.clone();
    cv::line(lines, {100, 200}, {700, 200}, {0, 0, 0}, 3);
    cv::line(lines, {100, 800}, {700, 800}, {0, 0, 0}, 3);
    cv::line(lines, {80, 230}, {80, 770}, {0, 0, 0}, 3);
    cv::line(lines, {720, 230}, {720, 770}, {0, 0, 0}, 3);
    EXPECT_TRUE((!has_table(lines))) << "Disconnected lines must not be a table";
}

TEST(TableDetection, RejectsEllipses) {
    cv::Mat blank(1000, 800, CV_8UC3, cv::Scalar(255, 255, 255));
    cv::Mat ellipse = blank.clone();
    cv::ellipse(ellipse, {400, 500}, {250, 300}, 0, 0, 360, {0, 0, 0}, 3);
    EXPECT_TRUE((!has_table(ellipse))) << "Ellipse must not be a table";
}
