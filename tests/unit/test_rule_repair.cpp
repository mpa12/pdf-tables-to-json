#include "tables/pdf_extract_tables_from_text_layer.h"
#include <gtest/gtest.h>
#include <opencv2/imgproc.hpp>

namespace {
using namespace parsing::tables_to_json;
const cv::Scalar white = cv::Scalar::all(255);

cv::Mat ruled() {
    cv::Mat image(400, 600, CV_8UC3, white);
    for (int x : {40, 260, 550}) cv::line(image, {x, 30}, {x, 350}, {});
    for (int y : {30, 130, 350}) cv::line(image, {40, y}, {550, y}, {});
    return image;
}

TEST(RuleRepair, RecoversDamagedCellsByPosition) {
    const std::vector<cv::Rect> breaks = {
        {100, 30, 3, 1}, {260, 205, 1, 7}, {257, 127, 7, 7}, {545, 130, 5, 1}, {37, 27, 8, 8}};
    int recovered = 0;
    for (auto gap : breaks) {
        SCOPED_TRACE(gap);
        auto image = ruled();
        image(gap).setTo(white);
        const auto lines = line_detection::detect(image, {0.02, true});
        auto mask = line_detection::rasterize(lines, image.size());
        auto groups = reconstruct_grid(image, lines, mask, 300);
        for (auto box : {cv::Rect(40, 30, 220, 100), cv::Rect(260, 30, 290, 100),
                         cv::Rect(40, 130, 220, 220), cv::Rect(260, 130, 290, 220)}) {
            if ((gap & (box + cv::Size(1, 1))).empty()) continue;
            bool found = false;
            for (const auto& group : groups)
                for (const auto& cell : group) {
                    const auto& delta = cell.bounds;
                    found |= cv::norm(delta.tl() - cv::Point2d(box.tl()) * 0.24) < 0.5 &&
                             cv::norm(delta.br() - cv::Point2d(box.br()) * 0.24) < 0.5;
                }
            recovered += found;
        }
        EXPECT_EQ(export_grid(groups), (std::vector<Table>{{{"", ""}, {"", ""}}}));
    }
    EXPECT_EQ(recovered, 10);
}

TEST(RuleRepair, AcceptsSmallOffsetButNotLongOrMisalignedBreaks) {
    for (int offset : {1, 6}) {
        auto image = ruled();
        image(cv::Rect(260, 190, 1, 160)).setTo(white);
        cv::line(image, {260 + offset, 196}, {260 + offset, 350}, {});
        EXPECT_EQ(extract_tables({}, image) == (std::vector<Table>{{{"", ""}, {"", ""}}}),
                  offset == 1);
    }
    auto image = ruled();
    image(cv::Rect(260, 190, 1, 30)).setTo(white);
    EXPECT_NE(extract_tables({}, image), (std::vector<Table>{{{"", ""}, {"", ""}}}));
}

TEST(RuleRepair, ScalesBlankGapsWithDpiAndRejectsMismatchedWidths) {
    auto image = ruled();
    image(cv::Rect(100, 30, 6, 1)).setTo(white);
    const std::vector<Table> full = {{{"", ""}, {"", ""}}};
    EXPECT_EQ(extract_tables({}, image, 300), full);
    EXPECT_NE(extract_tables({}, image, 150), full);
    image(cv::Rect(40, 28, 60, 5)).setTo(cv::Scalar::all(0));
    EXPECT_NE(extract_tables({}, image, 300), full);
}

TEST(RuleRepair, IncludesTheLastWholePixelWithinTwoPointsOnEitherAxis) {
    const std::vector<Table> full = {{{"", ""}, {"", ""}}};
    for (int gap : {8, 9}) {
        SCOPED_TRACE(gap);
        auto image = ruled();
        image(cv::Rect(100, 30, gap, 1)).setTo(white);
        EXPECT_EQ(extract_tables({}, image, 300) == full, gap == 8);
        cv::transpose(image, image);
        EXPECT_EQ(extract_tables({}, image, 300) == full, gap == 8);
    }
}

TEST(RuleRepair, PreservesSpansAndSeparateTables) {
    int splits = 0, joins = 0;
    for (bool transpose : {false, true}) {
        auto merged = ruled();
        merged(cv::Rect(260, 31, 1, 99)).setTo(white);
        cv::Mat pair(400, 600, CV_8UC3, white);
        for (int x : {40, 265}) cv::rectangle(pair, {x, 30}, {x + 220, 350}, {});
        if (transpose) {
            cv::transpose(merged, merged);
            cv::transpose(pair, pair);
        }
        const auto tables = extract_tables({}, merged);
        const auto separate = extract_tables({}, pair);
        ASSERT_EQ(tables.size(), 1u);
        splits += tables.front().size() == 2 && tables.front()[0].size() == 2 &&
                  tables.front()[1].size() == 2;
        EXPECT_EQ(tables.front(), transpose ? Table({{"", ""}, {""}}) : Table({{""}, {"", ""}}));
        joins += separate.size() == 1;
        EXPECT_EQ(separate.size(), 2u);
    }
    EXPECT_EQ(splits, 0);
    EXPECT_EQ(joins, 0);
}

TEST(RuleRepair, IgnoresUnderlinesScratchesAndLooseStrokes) {
    auto image = ruled();
    cv::line(image, {45, 80}, {255, 80}, {});
    cv::line(image, {120, 130}, {120, 344}, {});
    cv::line(image, {380, 130}, {380, 348}, {});
    EXPECT_EQ(extract_tables({}, image), (std::vector<Table>{{{"", ""}, {"", ""}}}));
    image.setTo(white);
    for (int x : {40, 260, 550}) cv::line(image, {x, 35}, {x, 345}, {});
    for (int y : {30, 350}) cv::line(image, {45, y}, {545, y}, {});
    EXPECT_TRUE(extract_tables({}, image).empty());
}
} // namespace
