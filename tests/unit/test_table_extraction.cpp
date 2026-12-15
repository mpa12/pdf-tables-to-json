#include <gtest/gtest.h>
#include "tables/tables_to_json.h"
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

TEST(TableExtraction, PreservesMultilineUnicodeAndEmptyRows) {
    auto image = grid({10, 140, 280}, {10, 40, 70, 120});
    const std::vector<Word> words = {{150, 42, 170, 52, "10"},   {20, 12, 50, 22, "Товар"},
                                     {150, 12, 180, 22, "Цена"}, {20, 42, 60, 52, "Red"},
                                     {65, 42, 100, 52, "apple"}, {20, 54, 60, 64, "second"}};
    EXPECT_TRUE((extract_tables(words, image, 72) ==
                 std::vector<Table>{{{"Товар", "Цена"}, {"Red apple\nsecond", "10"}, {"", ""}}}))
        << "Rules preserve multiline text, empty rows and Unicode";
}

TEST(TableExtraction, KeepsCloselySpacedRowsSeparate) {
    auto image = grid({10, 140, 280}, {10, 24, 38});
    EXPECT_TRUE((extract_tables({{20, 12, 60, 22, "First"}, {20, 26, 60, 36, "Second"}}, image,
                                72) == std::vector<Table>{{{"First", ""}, {"Second", ""}}}))
        << "Closely spaced rows stay separate across a rule";
}

TEST(TableExtraction, PreservesHorizontalSpans) {
    auto image = grid({10, 140, 280}, {10, 50, 90});
    // Remove only the divider, preserving the enclosing horizontal rules.
    // Thick rounded white strokes would also cut holes in those rules.
    cv::line(image, {140, 11}, {140, 49}, {255, 255, 255}, 1);
    EXPECT_TRUE((extract_tables({{160, 20, 200, 30, "Span"}}, image, 72) ==
                 std::vector<Table>{{{"Span"}, {"", ""}}}))
        << "Horizontal span creates only one actual cell";
}

TEST(TableExtraction, PreservesVerticalSpans) {
    auto image = grid({10, 140, 280}, {10, 50, 90});
    cv::line(image, {11, 50}, {139, 50}, {255, 255, 255}, 1);
    EXPECT_TRUE((extract_tables({{20, 60, 60, 70, "Span"}}, image, 72) ==
                 std::vector<Table>{{{"Span", ""}, {""}}}))
        << "Vertical span has no fabricated covered cell";
}

TEST(TableExtraction, DoesNotInventCellsAtDifferentColumnBoundaries) {
    auto image = grid({10, 280}, {10, 50, 90});
    cv::line(image, {100, 10}, {100, 50}, {0, 0, 0});
    cv::line(image, {180, 50}, {180, 90}, {0, 0, 0});
    EXPECT_TRUE((extract_tables({}, image, 72) == std::vector<Table>{{{"", ""}, {"", ""}}}))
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
    extract_tables({}, image, 72, &stats);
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
    EXPECT_TRUE((extract_tables(spur_words, spurred) == std::vector<Table>{{{"1420", "660", ""}}}))
        << "Narrow border spur preserves 660 after 1420 and a real empty cell";
    cv::Mat transposed;
    cv::transpose(spurred, transposed);
    EXPECT_TRUE((extract_tables({{50, 30, 57, 45, "1420"}, {50, 100, 57, 112, "660"}},
                                transposed) == std::vector<Table>{{{"1420"}, {"660"}, {""}}}))
        << "Horizontal narrow border spur preserves actual rows too";
    cv::rectangle(spurred, {307, 200}, {323, 240}, {0, 0, 0}, cv::FILLED);
    EXPECT_TRUE((extract_tables(spur_words, spurred) == std::vector<Table>{{{"1420", ""}}}))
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
    auto divided = clean.clone();
    cv::line(divided, {310, 200}, {310, 300}, {0, 0, 0});
    const auto divided_tables_1 = extract_tables({}, divided);
    ASSERT_FALSE(divided_tables_1.empty());
    ASSERT_GE(divided_tables_1.front().size(), 2u);
    EXPECT_EQ(divided_tables_1.front().at(1).size(), 4u)
        << "A genuine thin row-local divider without dangling ends is preserved";
    divided = clean.clone();
    cv::line(divided, {310, 100}, {310, 400}, {0, 0, 0});
    const auto divided_tables_2 = extract_tables({}, divided);
    ASSERT_FALSE(divided_tables_2.empty());
    ASSERT_GE(divided_tables_2.front().size(), 2u);
    EXPECT_EQ(divided_tables_2.front().at(1).size(), 4u)
        << "A genuine thin continuous column divider is preserved";
    divided = clean.clone();
    cv::line(divided, {310, 175}, {310, 330}, {0, 0, 0}, 5);
    const auto divided_tables_3 = extract_tables({}, divided);
    ASSERT_FALSE(divided_tables_3.empty());
    ASSERT_GE(divided_tables_3.front().size(), 2u);
    EXPECT_EQ(divided_tables_3.front().at(1).size(), 4u)
        << "A rule-width divider is not classified as a thin scratch";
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
