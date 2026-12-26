#include <gtest/gtest.h>
#include "ocr/border_cleanup.h"
#include <opencv2/imgproc.hpp>
using namespace parsing::text_layer_pdf;

TEST(TextCleaning, ErasesBorderFringesWithoutChangingTextOrInputs) {
    cv::Mat source(500, 700, CV_8UC3, cv::Scalar::all(255));
    // Measured rule width excludes a ragged two-pixel fringe, as in the scan.
    line_detection::Result rules{
        {{{50, 40, 50, 450}, false, 0, 3}, {{50, 40, 650, 40}, true, 0, 3}}};
    line_detection::draw(source, rules, cv::Scalar::all(0));
    for (int y = 55; y < 440; y += 17)
        cv::rectangle(source, {51, y, 2, 12}, cv::Scalar::all(80), cv::FILLED);
    for (int x = 70; x < 640; x += 23)
        cv::rectangle(source, {x, 41, 15, 2}, cv::Scalar::all(150), cv::FILLED);
    // Short divider belongs to a confirmed cell. Another short candidate is a
    // real pipe inside it; the short mask must NOT be dilated before selection.
    const cv::Rect cell(200, 150, 300, 180);
    line_detection::Result short_lines{
        {{{200, 150, 200, 329}, false, 0, 3}, {{300, 200, 300, 245}, false, 0, 3}}};
    line_detection::draw(source, short_lines, cv::Scalar::all(0));
    cv::rectangle(source, {201, 170, 2, 130}, cv::Scalar::all(100), cv::FILLED);
    // Letters/numbers start just outside the bounded erasure corridor.
    cv::putText(source, "A1B2", {56, 120}, cv::FONT_HERSHEY_SIMPLEX, 1, cv::Scalar::all(0), 2);
    cv::putText(source, "42", {206, 195}, cv::FONT_HERSHEY_SIMPLEX, 1, cv::Scalar::all(0), 2);
    cv::line(source, {580, 350}, {580, 385}, cv::Scalar::all(0), 2);
    const auto original = source.clone();
    const auto mask = line_detection::rasterize(short_lines, source.size());
    const auto original_mask = mask.clone();
    const auto cleaned = clean_for_ocr(source, rules, mask, {cell});
    EXPECT_EQ(cv::norm(source, original, cv::NORM_INF), 0) << "Cleaning modified source";
    EXPECT_EQ(cv::norm(mask, original_mask, cv::NORM_INF), 0) << "Cleaning modified cell mask";
    for (const cv::Rect area :
         {cv::Rect(48, 45, 5, 400), cv::Rect(60, 38, 580, 5), cv::Rect(198, 155, 5, 170)})
        EXPECT_EQ(cv::norm(cleaned(area), cv::Mat(area.size(), CV_8UC3, cv::Scalar::all(255)),
                           cv::NORM_INF),
                  0)
            << "Rule fringe survived";
    for (const cv::Rect area : {cv::Rect(54, 80, 140, 50), cv::Rect(204, 160, 70, 50),
                                cv::Rect(296, 196, 9, 54), cv::Rect(575, 345, 11, 46)})
        EXPECT_EQ(cv::norm(cleaned(area), original(area), cv::NORM_INF), 0)
            << "Adjacent text or legitimate pipe was erased";
    const auto no_rules = clean_for_ocr(source, {}, mask, {});
    EXPECT_EQ(cv::norm(no_rules, original, cv::NORM_INF), 0)
        << "Unconfirmed short strokes must remain untouched";
}

TEST(TextCleaning, ErasesSlantedRuleFringes) {
    // Slanted rules also need a margin, not just axis-aligned rectangles.
    cv::Mat slanted(500, 700, CV_8UC3, cv::Scalar::all(255));
    line_detection::Result slope{{{{100, 50, 107, 450}, false, -1, 2}}};
    cv::line(slanted, {100, 50}, {107, 450}, cv::Scalar::all(0), 3, cv::LINE_AA);
    const auto fixed = clean_for_ocr(slanted, slope, cv::Mat::zeros(slanted.size(), CV_8UC1), {});
    cv::Mat gray, dark;
    cv::cvtColor(fixed, gray, cv::COLOR_RGB2GRAY);
    cv::threshold(gray, dark, 200, 255, cv::THRESH_BINARY_INV);
    EXPECT_EQ(cv::countNonZero(dark), 0) << "Dark slanted rule fringe survived";
}

TEST(TextCleaning, FindsOrdinaryAndMergedCells) {
    cv::Mat grid(900, 1200, CV_8UC3, cv::Scalar(255, 255, 255));
    for (int y : {200, 400, 600}) cv::line(grid, {100, y}, {1100, y}, {0, 0, 0}, 3);
    for (int x : {100, 1100}) cv::line(grid, {x, 200}, {x, 600}, {0, 0, 0}, 3);
    cv::line(grid, {600, 400}, {600, 600}, {0, 0, 0}, 3);
    const auto detected = line_detection::detect(grid, {0.02, true});
    const auto cells = find_cells(line_detection::rasterize(detected, grid.size()));
    EXPECT_EQ(cells.size(), 3) << "Must find two ordinary cells and one merged cell";
}

TEST(TextCleaning, FindsNoCellsOnBlankPages) {
    EXPECT_TRUE(find_cells(cv::Mat::zeros(900, 1200, CV_8UC1)).empty());
}

TEST(TextCleaning, FollowsVariableWidthWithoutCrossingWhiteGaps) {
    for (int width : {1, 7}) {
        SCOPED_TRACE(width);
        cv::Mat geometry = cv::Mat::zeros(140, 180, CV_8U);
        cv::rectangle(geometry, {21 - width, 10, width, 120}, 255, cv::FILLED);
        cv::Mat gray = 255 - geometry;
        const int fringe = width == 1 ? 1 : 4;
        cv::rectangle(gray, {21, 40, fringe, 32}, 120, cv::FILLED);
        cv::line(gray, {21 + fringe, 40}, {21 + fringe, 71}, 220);
        // A pipe and decimal marks with a one-pixel gap from the rule.
        cv::line(gray, {22, 80}, {22, 111}, 0);
        cv::rectangle(gray, {22, 23, 3, 3}, 0, cv::FILLED);
        // The detector can also report the pipe as a short segment.
        cv::line(geometry, {22, 80}, {22, 111}, 255);
        const auto mask = border_erase_mask(gray, geometry, {{20, 10, 140, 120}}, 300);
        gray.setTo(255, mask);
        EXPECT_EQ(cv::countNonZero(gray.col(20) != 255), 0);
        EXPECT_EQ(cv::countNonZero(gray(cv::Rect(21, 40, 6, 32)) != 255), 0);
        EXPECT_EQ(cv::countNonZero(gray != 255), 32 + 9);
    }
}

TEST(TextCleaning, PreservesTouchingMinusAndAdjacentDigitsAndPunctuation) {
    cv::Mat geometry = cv::Mat::zeros(120, 300, CV_8U);
    cv::rectangle(geometry, {10, 10, 280, 100}, 255);
    cv::Mat gray = 255 - geometry;
    cv::line(gray, {10, 30}, {25, 30}, 0, 2);
    cv::putText(gray, "1 -1.25,1", {10, 85}, cv::FONT_HERSHEY_SIMPLEX, 1, 0, 2);
    cv::line(gray, {12, 65}, {12, 85}, 0);
    const auto original = gray.clone();
    const auto mask = border_erase_mask(gray, geometry, {{10, 10, 280, 100}}, 300);
    gray.setTo(255, mask);
    const cv::Rect inside(11, 11, 278, 98);
    EXPECT_EQ(cv::norm(gray(inside), original(inside), cv::NORM_INF), 0);
    EXPECT_EQ(cv::countNonZero((gray < 255) & geometry), 0);
}

TEST(TextCleaning, KeepsShortContactsBesideDamagedDividerAndJunction) {
    for (int resolution : {150, 300, 600}) {
        SCOPED_TRACE(resolution);
        const int unit = std::max(1, resolution / 300);
        cv::Mat geometry = cv::Mat::zeros(300, 360, CV_8U);
        const std::vector<cv::Rect> cells{
            {30, 30, 151, 121}, {180, 30, 151, 121}, {30, 150, 151, 121}, {180, 150, 151, 121}};
        for (auto cell : cells) cv::rectangle(geometry, cell, 255);
        cv::Mat ink = geometry.clone();
        ink(cv::Rect(181, 60, 2 * unit, 60)).setTo(255);
        ink(cv::Rect(180, 85, 2 * unit + 1, 2)).setTo(0);
        cv::Mat gray = 255 - ink;
        const cv::Rect contact(181, 189, 24, 3);
        gray(contact).setTo(0);
        const auto mask = border_erase_mask(gray, geometry, cells, resolution);
        EXPECT_EQ(cv::countNonZero(ink & ~mask), 0);
        EXPECT_EQ(cv::countNonZero(mask(contact)), 0);
    }
}
