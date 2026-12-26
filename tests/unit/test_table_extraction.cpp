#include <gtest/gtest.h>
#include <opencv2/imgproc.hpp>
#include "tables/pdf_extract_tables_from_text_layer.h"
using namespace parsing::tables_to_json;
#include <sstream>
#include <nlohmann/json.hpp>

namespace {
cv::Mat grid(const std::vector<int>& xs, const std::vector<int>& ys) {
    cv::Mat image(400, 400, CV_8UC3, cv::Scalar(255, 255, 255));
    for (int x : xs) cv::line(image, {x, ys.front()}, {x, ys.back()}, {0, 0, 0});
    for (int y : ys) cv::line(image, {xs.front(), y}, {xs.back(), y}, {0, 0, 0});
    return image;
}
} // namespace

TEST(TableExtraction, RepairsOnlySourceSupportedJunctions) {
    // Reproduce a rule whose last 18 pixels contain short ink islands that
    // cannot meet the detector's minimum run length. The two-pixel gaps are
    // visible in the source; blindly closing the mask is not needed.
    cv::Mat junction(800, 1000, CV_8UC3, cv::Scalar(255, 255, 255));
    for (int x : {100, 400, 700}) cv::line(junction, {x, 100}, {x, 400}, {0, 0, 0});
    for (int y : {100, 200, 300, 400}) cv::line(junction, {100, y}, {700, y}, {0, 0, 0});
    const auto intact_junction = junction.clone();
    for (int x : {682, 688, 694}) junction(cv::Rect(x, 200, 2, 1)).setTo(cv::Scalar(255, 255, 255));
    const std::vector<Word> junction_words = {{30, 55, 45, 65, "1210"},
                                              {120, 55, 145, 65, "13 847"}};
    const std::vector<Table> junction_expected = {{{"", ""}, {"1210", "13 847"}, {"", ""}}};
    const std::vector<Table> junction_empty = {{{"", ""}, {"", ""}, {"", ""}}};
    EXPECT_EQ(extract_tables(junction_words, intact_junction), junction_expected)
        << "Intact junction grid matches independent text golden";
    EXPECT_EQ(extract_tables({}, intact_junction), junction_empty)
        << "Intact junction grid matches independent empty golden";
    EXPECT_EQ(extract_tables(junction_words, junction), junction_expected)
        << "Source-supported fragmented tail closes its existing T junction";
    EXPECT_EQ(extract_tables({}, junction), junction_empty)
        << "Junction repair preserves genuine empty cells independently of text";
    cv::Mat horizontal_junction;
    cv::transpose(junction, horizontal_junction);
    cv::Mat horizontal_intact;
    cv::transpose(intact_junction, horizontal_intact);
    const std::vector<Table> horizontal_expected = {{{"", "", ""}, {"", "", ""}}};
    EXPECT_EQ(extract_tables({}, horizontal_intact), horizontal_expected)
        << "Transposed intact grid matches independent golden";
    EXPECT_EQ(extract_tables({}, horizontal_junction), horizontal_expected)
        << "Fragmented vertical T junction is repaired symmetrically";
    auto open_junction = intact_junction.clone();
    open_junction(cv::Rect(682, 200, 18, 1)).setTo(cv::Scalar(255, 255, 255));
    EXPECT_NE(extract_tables({}, open_junction), (extract_tables({}, intact_junction)))
        << "An unsupported open border is not repaired";
}

TEST(TableExtraction, SignOffsetIsInclusiveButGapAndHeightLimitsAreExclusive) {
    const Word number{40, 10, 90, 30, "123"};
    EXPECT_EQ(cell_text({number, {15, 25, 21, 27, "-"}}), "- 123");
    EXPECT_EQ(cell_text({number, {15, 26, 21, 28, "-"}}), "123\n-");
    EXPECT_EQ(cell_text({number, {15, 25, 20, 27, "-"}}), "123\n-");
    EXPECT_EQ(cell_text({number, {15, 21, 21, 31, "-"}}), "123\n-");
}

TEST(TableExtraction, KeepsThinSignsOnTheDigitLineInEitherVerticalOrder) {
    const Word number{20, 10, 70, 30, "00123"};
    EXPECT_EQ(cell_text({number, {5, 17, 15, 19, "-"}}), "- 00123");
    EXPECT_EQ(cell_text({number, {5, 21, 15, 23, "−"}}), "− 00123");
    EXPECT_EQ(cell_text({{20, 10, 70, 30, "Text"}, {5, 21, 15, 23, "-"}}), "Text\n-");
    EXPECT_EQ(cell_text({number, {80, 21, 90, 23, "-"}}), "00123\n-");
    EXPECT_EQ(cell_text({number, {5, 35, 15, 37, "-"}}), "00123\n-");
}

TEST(TableExtraction, PreservesMultilineUnicodeAndEmptyRows) {
    auto image = grid({10, 140, 280}, {10, 40, 70, 120});
    const std::vector<Word> words = {{150, 42, 170, 52, "10"},   {20, 12, 50, 22, "Товар"},
                                     {150, 12, 180, 22, "Цена"}, {20, 42, 60, 52, "Red"},
                                     {65, 42, 100, 52, "apple"}, {20, 54, 60, 64, "second"}};
    EXPECT_EQ(extract_tables(words, image, 72),
              (std::vector<Table>{{{"Товар", "Цена"}, {"Red apple\nsecond", "10"}, {"", ""}}}))
        << "Rules preserve multiline text, empty rows and Unicode";
}

TEST(TableExtraction, KeepsCloselySpacedRowsSeparate) {
    auto image = grid({10, 140, 280}, {10, 24, 38});
    EXPECT_EQ(extract_tables({{20, 12, 60, 22, "First"}, {20, 26, 60, 36, "Second"}}, image, 72),
              (std::vector<Table>{{{"First", ""}, {"Second", ""}}}))
        << "Closely spaced rows stay separate across a rule";
}

TEST(TableExtraction, PreservesHorizontalSpans) {
    auto image = grid({10, 140, 280}, {10, 50, 90});
    // Remove only the divider, preserving the enclosing horizontal rules.
    // Thick rounded white strokes would also cut holes in those rules.
    cv::line(image, {140, 11}, {140, 49}, {255, 255, 255}, 1);
    EXPECT_EQ(extract_tables({{160, 20, 200, 30, "Span"}}, image, 72),
              (std::vector<Table>{{{"Span"}, {"", ""}}}))
        << "Horizontal span creates only one actual cell";
}

TEST(TableExtraction, PreservesVerticalSpans) {
    auto image = grid({10, 140, 280}, {10, 50, 90});
    cv::line(image, {11, 50}, {139, 50}, {255, 255, 255}, 1);
    EXPECT_EQ(extract_tables({{20, 60, 60, 70, "Span"}}, image, 72),
              (std::vector<Table>{{{"Span", ""}, {""}}}))
        << "Vertical span has no fabricated covered cell";
}

TEST(TableExtraction, DoesNotInventCellsAtDifferentColumnBoundaries) {
    auto image = grid({10, 280}, {10, 50, 90});
    cv::line(image, {100, 10}, {100, 50}, {0, 0, 0});
    cv::line(image, {180, 50}, {180, 90}, {0, 0, 0});
    EXPECT_EQ(extract_tables({}, image, 72), (std::vector<Table>{{{"", ""}, {"", ""}}}))
        << "Different column boundaries do not create phantom cells";
}

TEST(TableExtraction, FindsSideBySideEmptyTables) {
    auto image = grid({10, 100}, {10, 60});
    cv::rectangle(image, {200, 10}, {300, 60}, {0, 0, 0});
    EXPECT_EQ(extract_tables({}, image, 72).size(), 2) << "Side-by-side empty tables";
}

TEST(TableExtraction, ReportsAndResetsOmittedWordsWithoutRules) {
    cv::Mat image(400, 400, CV_8UC3, cv::Scalar::all(255));
    const std::vector<Word> words = {{150, 42, 170, 52, "10"},   {20, 12, 50, 22, "Товар"},
                                     {150, 12, 180, 22, "Цена"}, {20, 42, 60, 52, "Red"},
                                     {65, 42, 100, 52, "apple"}, {20, 54, 60, 64, "second"}};
    ExtractionStats stats;
    EXPECT_TRUE((extract_tables(words, image, 72, &stats).empty()))
        << "No whitespace fallback without rules";
    EXPECT_EQ(stats.omitted_words, words.size())
        << "Omitted words are reported without diagnostics";
    EXPECT_TRUE(extract_tables({}, image, 72, &stats).empty());
    EXPECT_EQ(stats.omitted_words, 0) << "Extraction statistics are reset for each call";
}

TEST(TableExtraction, SkipsOpenFrames) {
    cv::Mat image(400, 400, CV_8UC3, cv::Scalar::all(255));
    cv::line(image, {10, 10}, {100, 10}, {0, 0, 0});
    cv::line(image, {10, 10}, {10, 60}, {0, 0, 0});
    cv::line(image, {100, 10}, {100, 60}, {0, 0, 0});
    EXPECT_TRUE((extract_tables({}, image, 72).empty())) << "Open frames are skipped";
}

TEST(TableExtraction, RepairsNarrowSpursButNotBroadIndentations) {
    // A scanned border spur makes a narrow slit, not a missing or merged cell.
    // Match the sample's ~48px-high cell at 300 DPI and near-full-height spur.
    cv::Mat spurred(800, 1000, CV_8UC3, cv::Scalar(255, 255, 255));
    for (int x : {100, 250, 560, 850}) cv::line(spurred, {x, 200}, {x, 250}, {0, 0, 0});
    for (int y : {200, 250}) cv::line(spurred, {100, y}, {850, y}, {0, 0, 0});
    const std::vector<Word> spur_words = {{30, 50, 45, 57, "1420"}, {100, 50, 112, 57, "660"}};
    cv::line(spurred, {315, 200}, {315, 245}, {0, 0, 0});
    EXPECT_EQ(extract_tables(spur_words, spurred), (std::vector<Table>{{{"1420", "660", ""}}}))
        << "Narrow border spur preserves 660 after 1420 and a real empty cell";
    cv::Mat transposed;
    cv::transpose(spurred, transposed);
    EXPECT_EQ(extract_tables({{50, 30, 57, 45, "1420"}, {50, 100, 57, 112, "660"}}, transposed),
              (std::vector<Table>{{{"1420"}, {"660"}, {""}}}))
        << "Horizontal narrow border spur preserves actual rows too";
    cv::rectangle(spurred, {307, 200}, {323, 240}, {0, 0, 0}, cv::FILLED);
    EXPECT_EQ(extract_tables(spur_words, spurred), (std::vector<Table>{{{"1420", ""}}}))
        << "Broad nonrectangular indentation is not repaired as a cell";
}

TEST(TableExtraction, RepairsThinScratchesButPreservesGenuineDividers) {
    cv::Mat scratched(800, 1000, CV_8UC3, cv::Scalar(255, 255, 255));
    for (int x : {100, 250, 560, 850}) cv::line(scratched, {x, 100}, {x, 400}, {0, 0, 0}, 5);
    for (int y : {100, 200, 300, 400}) cv::line(scratched, {100, y}, {850, y}, {0, 0, 0}, 5);
    const auto clean = scratched.clone();
    const std::vector<Word> scratch_words = {{30, 55, 45, 65, "1220"}, {100, 55, 112, 65, "2619"}};
    cv::line(scratched, {310, 175}, {310, 330}, {0, 0, 0});
    const std::vector<Table> scratch_expected = {
        {{"", "", ""}, {"1220", "2619", ""}, {"", "", ""}}};
    const std::vector<Table> scratch_empty = {{{"", "", ""}, {"", "", ""}, {"", "", ""}}};
    EXPECT_EQ(extract_tables(scratch_words, clean), scratch_expected)
        << "Clean scratch grid matches independent text golden";
    EXPECT_EQ(extract_tables({}, clean), scratch_empty)
        << "Clean scratch grid matches independent empty golden";
    EXPECT_EQ(extract_tables(scratch_words, scratched), scratch_expected)
        << "Thin scratch with two dangling ends does not split a numeric cell";
    EXPECT_EQ(extract_tables({}, scratched), scratch_empty)
        << "Scratch repair is geometric and preserves genuinely empty cells";
    struct DividerCase {
        const char* description;
        int top;
        int bottom;
        int thickness;
    };
    for (const auto& divider :
         {DividerCase{"thin row-local divider without dangling ends", 200, 300, 1},
          DividerCase{"thin continuous column divider", 100, 400, 1},
          DividerCase{"rule-width divider with dangling ends", 175, 330, 5}}) {
        SCOPED_TRACE(divider.description);
        auto divided = clean.clone();
        cv::line(divided, {310, divider.top}, {310, divider.bottom}, {0, 0, 0}, divider.thickness);
        const auto tables = extract_tables({}, divided);
        ASSERT_FALSE(tables.empty());
        ASSERT_GE(tables.front().size(), 2u);
        EXPECT_EQ(tables.front().at(1).size(), 4u);
    }
}

TEST(TableExtraction, EscapesJsonControls) {
    EXPECT_EQ(json_string("\"\\\n\t\r\x01"), "\"\\\"\\\\\\u000a\\u0009\\u000d\\u0001\"")
        << "Escape JSON controls";
}

TEST(TableExtraction, PreservesUtf8InJson) {
    EXPECT_EQ(json_string("Яблоко"), "\"Яблоко\"") << "Preserve UTF-8";
}

TEST(TableExtraction, SerializesPageAndRaggedRowsWithoutDataLoss) {
    std::ostringstream serialized;
    const Table serialized_table = {{"Яблоко", "", "0010"}, {"\"\\\n\t\r\x01"}};
    write_table(serialized, 2, serialized_table);
    EXPECT_EQ(nlohmann::json::parse(serialized.str()),
              (nlohmann::json{{"page", 2}, {"table", serialized_table}}))
        << "JSON schema preserves Unicode, escapes, empty strings, leading zeros and ragged rows";
}

TEST(LogicalGrid, MixedSpansAcrossUnevenHeaderLevels) {
    std::vector<GridCell> cells;
    for (auto box : std::vector<cv::Rect2d>{{0, 0, 120, 10},
                                            {0, 10, 15, 60},
                                            {15, 10, 105, 20},
                                            {15, 30, 25, 40},
                                            {40, 30, 80, 10},
                                            {40, 40, 80, 30}})
        cells.push_back({box, {}, {}});
    index_cells(cells);
    const std::vector<CellRange> expected{{0, 0, 1, 3}, {1, 0, 3, 1}, {1, 1, 1, 2},
                                          {2, 1, 2, 1}, {2, 2, 1, 1}, {3, 2, 1, 1}};
    for (size_t i = 0; i < cells.size(); ++i) {
        SCOPED_TRACE(i);
        ASSERT_TRUE(cells[i].range);
        const auto& r = *cells[i].range;
        EXPECT_EQ(r.row, expected[i].row);
        EXPECT_EQ(r.column, expected[i].column);
        EXPECT_EQ(r.rowspan, expected[i].rowspan);
        EXPECT_EQ(r.colspan, expected[i].colspan);
    }
    Grid groups{cells};
    assign_words(groups, {{20, 15, 30, 20, "001"}, {42, 42, 60, 55, "end"}});
    EXPECT_EQ(export_grid(groups), (std::vector<Table>{{{""}, {"", "001"}, {"", ""}, {"end"}}}));
}

TEST(LogicalGrid, CloseEdgesKeepBothEndsOfNarrowCells) {
    std::vector<GridCell> group{{{0, 0, 10, 10}, {}, {}},
                                {{10, 0, 1, 10}, {}, {}},
                                {{11, 0, 50, 10}, {}, {}},
                                {{0, 10, 61, 1}, {}, {}},
                                {{0, 11, 61, 50}, {}, {}}};
    index_cells(group);
    for (auto& cell : group) ASSERT_TRUE(cell.range);
    EXPECT_EQ(group[1].range->column, 1u);
    EXPECT_EQ(group[1].range->colspan, 1u);
    EXPECT_EQ(group[2].range->column, 2u);
    EXPECT_EQ(group[3].range->colspan, 3u);
    EXPECT_EQ(group[3].range->rowspan, 1u);
    EXPECT_EQ(group[4].range->row, 2u);
}

TEST(LogicalGrid, OffsetSeparatorsDoNotCreatePhantomColumns) {
    std::vector<GridCell> group{{{0, 0, 40, 20}, {}, {}},
                                {{40.5, 0, 60, 20}, {}, {}},
                                {{0, 20, 41.5, 20}, {}, {}},
                                {{41, 20, 59, 20}, {}, {}}};
    index_cells(group);
    for (size_t i = 0; i < group.size(); ++i) {
        ASSERT_TRUE(group[i].range);
        EXPECT_EQ(group[i].range->column, i % 2);
        EXPECT_EQ(group[i].range->colspan, 1u);
    }
    EXPECT_EQ(grid_edges({0, 1.5, 3}), (std::vector<double>{0.75, 3}));
}

TEST(LogicalGrid, RejectsOverlapAndDegenerateBoundsWithoutLosingCells) {
    std::vector<GridCell> group{{{0, 0, 40, 40}, {}, {}}, {{40, 20, 60, 20}, {}, {}}};
    index_cells(group);
    ASSERT_TRUE(group[0].range);
    for (auto bad : {cv::Rect2d(20, 20, 60, 20), cv::Rect2d(40, 20, 0, 20)}) {
        group[1].bounds = bad;
        index_cells(group);
        EXPECT_FALSE(group[0].range);
        EXPECT_FALSE(group[1].range);
        EXPECT_EQ(export_grid({group}), (std::vector<Table>{{{""}, {""}}}));
    }
}

TEST(LogicalGrid, OneCellSpansTwoRowsAndTwoColumns) {
    std::vector<GridCell> group{{{0, 0, 90, 40}, {}, {}},
                                {{90, 0, 30, 15}, {}, {}},
                                {{90, 15, 30, 25}, {}, {}},
                                {{0, 40, 25, 30}, {}, {}},
                                {{25, 40, 95, 30}, {}, {}}};
    index_cells(group);
    ASSERT_TRUE(group.front().range);
    EXPECT_EQ(group.front().range->rowspan, 2u);
    EXPECT_EQ(group.front().range->colspan, 2u);
    ASSERT_TRUE(group.back().range);
    EXPECT_EQ(group.back().range->row, 2u);
    EXPECT_EQ(group.back().range->column, 1u);
    EXPECT_EQ(group.back().range->colspan, 2u);
}

TEST(LogicalGrid, TracksDriftingRuleAndKeepsOriginalWordBoxes) {
    std::vector<GridCell> cells;
    for (int i = 0; i < 4; ++i) {
        double x = 30 + 1.5 * i;
        cells.push_back({{0, 20.0 * i, x + 3, 20}, {}, {}});
        cells.push_back({{x, 20.0 * i, 100 - x, 20}, {}, {}});
    }
    index_cells(cells);
    for (size_t i = 0; i < cells.size(); ++i) {
        ASSERT_TRUE(cells[i].range);
        EXPECT_EQ(cells[i].range->column, i % 2);
        EXPECT_EQ(cells[i].range->row, i / 2);
        EXPECT_EQ(cells[i].range->colspan, 1u);
    }
    EXPECT_DOUBLE_EQ(cells.front().bounds.width, 33);
    EXPECT_DOUBLE_EQ(cells.back().bounds.x, 34.5);
}
