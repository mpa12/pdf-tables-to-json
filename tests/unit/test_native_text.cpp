#include "pipeline/page_processing.h"
#include "pipeline/grid_selection.h"
#include "pdf/coordinates.h"
#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <limits>

namespace {
using parsing::process_pdf::Coverage;
using parsing::process_pdf::detail::assess_cell;
using parsing::tables_to_json::GridCell;

parsing::tables_to_json::Word word(cv::Rect box) {
    constexpr double scale = parsing::pdf::points_per_pixel(parsing::pdf::default_dpi);
    return {box.x * scale, box.y * scale, box.br().x * scale, box.br().y * scale, "123"};
}

using parsing::process_pdf::WordQuality;
using parsing::process_pdf::detail::assess_words;

TEST(TextLayer, NeedsNoLanguageOrMinimumWordCount) {
    EXPECT_EQ(assess_words({}, {100, 100}).quality(), WordQuality::absent);
    for (const auto* value : {"7", "№", "−", ",", "Москва", "𐐀"}) {
        SCOPED_TRACE(value);
        const auto evidence = assess_words({{1, 2, 10, 12, value}}, {100, 100});
        EXPECT_EQ(evidence.quality(), WordQuality::potentially_usable);
        EXPECT_EQ(evidence.usable, 1u);
    }
}

TEST(TextLayer, DistinguishesBlanksFromInvalidSequencesAndReplacementCharacters) {
    const auto blank = assess_words(
        {{1, 2, 10, 12, ""}, {1, 2, 10, 12, " \t\r\n"}, {1, 2, 10, 12, "\xc2\xa0\xe2\x80\x83"}},
        {100, 100});
    EXPECT_EQ(blank.quality(), WordQuality::absent);
    EXPECT_EQ(blank.blank, 3u);
    for (const auto* value :
         {"1\xc3", "\xc0\xaf", "\xe2(\xa1", "\xed\xa0\x80", "\x80", "\xf4\x90\x80\x80"}) {
        const auto evidence = assess_words({{1, 2, 10, 12, value}}, {100, 100});
        EXPECT_EQ(evidence.quality(), WordQuality::suspicious);
        EXPECT_EQ(evidence.invalid_utf8, 1u);
        EXPECT_EQ(evidence.usable, 0u);
    }
    const auto mixed = assess_words({{1, 2, 10, 12, "1�3"}, {20, 2, 30, 12, "4"}}, {100, 100});
    EXPECT_EQ(mixed.quality(), WordQuality::suspicious);
    EXPECT_EQ(mixed.replacement, 1u);
    EXPECT_EQ(mixed.usable, 1u);
}

TEST(TextLayer, RetainsEvidenceFromTheExistingPageWordFilter) {
    using namespace parsing::tables_to_json;
    WordFilterCounts dropped;
    EXPECT_FALSE(keep_page_word({0, 0, 10, 10, " \t"}, &dropped));
    EXPECT_FALSE(keep_page_word({0, 0, 0, 10, "0"}, &dropped));
    EXPECT_FALSE(keep_page_word({0, 10, 10, 5, "1"}, &dropped));
    EXPECT_FALSE(
        keep_page_word({0, 0, std::numeric_limits<double>::infinity(), 10, "2"}, &dropped));
    EXPECT_FALSE(
        keep_page_word({std::numeric_limits<double>::quiet_NaN(), 0, 10, 10, "3"}, &dropped));
    EXPECT_TRUE(keep_page_word({1, 2, 10, 12, "�"}, &dropped));
    const auto evidence = assess_words({}, {100, 100}, dropped);
    EXPECT_EQ(evidence.quality(), WordQuality::suspicious);
    EXPECT_EQ(evidence.blank, 1u);
    EXPECT_EQ(evidence.invalid_boxes, 4u);
    EXPECT_EQ(assess_words({{1, 2, 1, 12, "X"}}, {100, 100}).invalid_boxes, 1u);
}

TEST(TextLayer, FlagsImplausiblePositionsButAllowsMinorClipping) {
    const auto evidence = assess_words(
        {{-1, 0, 10, 10, "7"}, {-25, 0, 1, 10, "A"}, {1, 100, 10, 110, "B"}, {0, 0, 1e9, 1e9, "C"}},
        {100, 100});
    EXPECT_EQ(evidence.quality(), WordQuality::suspicious);
    EXPECT_EQ(evidence.outside_page, 3u);
    EXPECT_EQ(evidence.usable, 1u);
}

TEST(TextLayer, CountsCoincidentCopiesAndExtremeOverlapWithoutRewritingValues) {
    using namespace parsing::tables_to_json;
    const std::vector<Word> words{{1, 2, 11, 12, "001"},
                                  {31, 2, 41, 12, "001"},
                                  {2, 2, 12, 12, "ABC"},
                                  {1, 2, 11, 12, "001"}};
    const auto evidence = assess_words(words, {100, 100});
    EXPECT_EQ(evidence.quality(), WordQuality::suspicious);
    EXPECT_EQ(evidence.duplicates, 1u);
    EXPECT_EQ(evidence.overlaps, 1u);
    EXPECT_EQ(evidence.usable, 2u);
    Grid grid{{{{0, 0, 20, 20}, {}, {}}, {{20, 0, 20, 20}, {}, {}}}};
    assign_words(grid, {words[0], words[1]});
    const auto assigned = parsing::process_pdf::detail::assess_assigned_words(grid, {100, 100});
    EXPECT_EQ(assigned.quality(), WordQuality::potentially_usable);
    EXPECT_EQ(assigned.usable, 2u);
    EXPECT_EQ(export_grid(grid), (std::vector<Table>{{{"001", "001"}}}));
}

class ExportObserver : public parsing::debug::PageObserver {
  public:
    MOCK_METHOD(void, grid_selected,
                (int, const cv::Mat&, const parsing::debug::GridTrace&,
                 const parsing::process_pdf::detail::GridSelection&),
                (override));
    MOCK_METHOD(void, borders_ready, (const cv::Mat&, const cv::Mat&), (override));
    MOCK_METHOD(void, cells_read,
                (const cv::Mat&, const parsing::tables_to_json::Grid&,
                 const parsing::debug::CellTraces&),
                (override));
    MOCK_METHOD(void, cells_exported,
                (const parsing::tables_to_json::Grid&, const parsing::debug::CellTraces&,
                 const parsing::tables_to_json::ExportMap&,
                 const std::vector<parsing::tables_to_json::Table>&),
                (override));
};

TEST(NativeText, ExportsAttachedWordsWithoutPageImagesOrOcr) {
    using namespace parsing::process_pdf::detail;
    using namespace parsing::tables_to_json;
    GridSelection selection;
    selection.grid = {
        {{{50, 20, 50, 20}, {}, {}}, {{0, 0, 100, 20}, {}, {}}, {{0, 20, 50, 20}, {}, {}}}};
    ExtractionStats stats;
    attach_pdf_words(
        selection,
        {{10, 5, 40, 15, "Title"}, {45, 25, 70, 35, "0012"}, {10, 50, 40, 60, "Outside"}}, stats);
    EXPECT_EQ(stats.omitted_words, 1u);
    const std::vector<Table> expected{{{"Title"}, {"", "0012"}}};
    auto plain = selection.grid;
    EXPECT_EQ(export_cells(plain), expected);

    const auto& group = selection.grid.front();
    const std::vector<std::vector<const GridCell*>> rows{{&group[1]}, {&group[2], &group[0]}};
    testing::StrictMock<ExportObserver> observer;
    EXPECT_CALL(observer,
                cells_exported(testing::Ref(selection.grid), testing::_,
                               testing::ElementsAre(testing::Field(&ExportedGroup::rows, rows)),
                               expected));
    EXPECT_EQ(export_cells(selection.grid, {}, &observer), expected);
}

TEST(NativeText, DistinguishesWhitePaleAndImageOnlyCellsWithoutChangingTheImages) {
    cv::Mat gray(60, 110, CV_8U, cv::Scalar(255));
    cv::Mat binary = gray.clone();
    GridCell cell{{}, {10, 10, 90, 40}, {}};
    const cv::Rect box(30, 20, 40, 20);
    gray.at<uchar>(0, 0) = 0; // Outside the cell.
    auto result = assess_cell(cell, gray, binary, false);
    EXPECT_EQ(result.state, Coverage::confirmed_empty);
    EXPECT_EQ(result.reason, "blankInterior");
    gray(box).setTo(232);
    result = assess_cell(cell, gray, binary, false);
    EXPECT_EQ(result.state, Coverage::uncertain);
    EXPECT_EQ(result.reason, "possiblePaleInk");
    cell.words = {word(box)};
    result = assess_cell(cell, gray, binary, false);
    EXPECT_EQ(result.state, Coverage::uncertain);
    EXPECT_EQ(result.reason, "noInk");
    cell.words.clear();
    binary(box).setTo(0);
    result = assess_cell(cell, gray, binary, true);
    EXPECT_EQ(result.state, Coverage::missing_text);
    EXPECT_EQ(result.reason, "inkWithoutWords");
    cell.words = {word(box)};
    result = assess_cell(cell, gray, binary, true);
    EXPECT_EQ(result.state, Coverage::reliable_native);
    EXPECT_EQ(result.reason, "covered");
    EXPECT_EQ(cell.words.at(0).text, "123");
    EXPECT_EQ(cv::countNonZero(gray(box) != 232), 0);
    EXPECT_EQ(cv::countNonZero(binary(box)), 0);
    cell.interior = {120, 10, 10, 10};
    result = assess_cell(cell, gray, binary, false);
    EXPECT_EQ(result.state, Coverage::uncertain);
    EXPECT_EQ(result.reason, "outsidePage");
}

TEST(NativeText, RejectsMissingSecondLineEvenWhenTheFirstIsSelectable) {
    cv::Mat page(90, 120, CV_8U, cv::Scalar(255));
    const cv::Rect first(30, 20, 50, 15), second(35, 50, 50, 15);
    page(first).setTo(0);
    page(second).setTo(0);
    GridCell cell{{}, {10, 10, 100, 70}, {word(first)}};
    const auto result = assess_cell(cell, page, page, false);
    EXPECT_EQ(result.state, Coverage::incomplete);
    EXPECT_EQ(result.reason, "uncoveredInk");
    ASSERT_EQ(cell.words.size(), 1u);
    cell.words.push_back(word(second));
    EXPECT_EQ(assess_cell(cell, page, page, false).state, Coverage::reliable_native);
}

TEST(NativeText, AcceptsExactlyFivePercentMissingInkAndCountsOnlyShadesBelow225) {
    const cv::Rect region(10, 10, 90, 40);
    const cv::Rect box(40, 20, 19, 10);
    const GridCell cell{{}, region, {word(box)}};
    cv::Mat page(60, 110, CV_8U, cv::Scalar(255));
    page(box).setTo(224);
    page(cv::Rect(65, 20, 1, 10)).setTo(0);
    page.at<uchar>(20, 66) = 225;
    EXPECT_EQ(assess_cell(cell, page, page, false).state, Coverage::reliable_native);
    page.at<uchar>(20, 66) = 224;
    EXPECT_EQ(assess_cell(cell, page, page, false).state, Coverage::incomplete);
}

TEST(NativeText, RoundsOriginAndExtentSeparatelyBeforeClippingToTheCell) {
    const cv::Rect region(8, 8, 16, 16);
    cv::Mat page(32, 32, CV_8U, cv::Scalar(255));
    // 2.5 pt starts at 10.42 px; 1.3 pt spans 5.42 px. Rounding the far
    // edge instead would incorrectly cover pixel 15 on either axis.
    const GridCell cell{{}, region, {{2.5, 2.5, 3.8, 3.8, "X"}}};
    page.at<uchar>(10, 10) = 0;
    page.at<uchar>(14, 14) = 0;
    EXPECT_EQ(assess_cell(cell, page, page, false).state, Coverage::reliable_native);
    page.at<uchar>(14, 15) = 0;
    EXPECT_EQ(assess_cell(cell, page, page, false).state, Coverage::incomplete);
    page.at<uchar>(14, 15) = 255;
    page.at<uchar>(15, 14) = 0;
    EXPECT_EQ(assess_cell(cell, page, page, false).state, Coverage::incomplete);
}

TEST(NativeText, RequiresDistinctVisibleInkAndDecodableTextForEveryWord) {
    const cv::Rect region(5, 5, 60, 30);
    const cv::Rect first(10, 10, 12, 12), second(35, 10, 12, 12);
    cv::Mat page(40, 70, CV_8U, cv::Scalar(255));
    GridCell cell{{}, region, {word(first), word(second)}};
    const auto invalid = [&](const char* reason) {
        const auto result = assess_cell(cell, page, page, false);
        EXPECT_EQ(result.state, Coverage::invalid_words);
        EXPECT_EQ(result.reason, reason);
    };
    invalid("noInk");
    page(first).setTo(0);
    invalid("wordWithoutInk");
    cell.words.back() = word(first);
    invalid("overlappingWords");
    cell.words.back() = word(second);
    page(second).setTo(0);
    EXPECT_EQ(assess_cell(cell, page, page, false).state, Coverage::reliable_native);
    cell.words.back().text = "1�3";
    invalid("replacementCharacter");
    EXPECT_EQ(cell.words.back().text, "1�3");
    cell.words.back().text = "1\xc3";
    invalid("invalidUtf8");
    cell.words.back().text = "\xc2\xa0";
    invalid("blankWord");
    cell.words.back() = word({35, 10, 0, 12});
    invalid("invalidBox");
    cell.words.back().right = std::numeric_limits<double>::quiet_NaN();
    invalid("invalidBox");
}

TEST(NativeText, KeepsWarningsLocalToThePhysicalCellAndSeparateFromTheInkTest) {
    using namespace parsing::process_pdf::detail;
    GridSelection selection;
    cv::Mat page(80, 120, CV_8U, cv::Scalar(255));
    const cv::Rect small(20, 10, 5, 5), large(19, 9, 40, 15), value(70, 50, 20, 10);
    page(large).setTo(0);
    page(value).setTo(0);
    selection.binary = page.clone();
    selection.grid.resize(4);
    selection.grid[1] = {{{}, {60, 40, 50, 30}, {word(value)}},
                         {{},
                          {10, 5, 100, 30},
                          {word(small), word(large)},
                          parsing::tables_to_json::CellRange{0, 0, 1, 2}},
                         {{}, {10, 40, 50, 30}, {}}};
    const auto tables = assess_tables(selection, page);
    ASSERT_EQ(tables.size(), 1u);
    const auto& table = tables.front();
    EXPECT_EQ(table.group, 1u);
    ASSERT_EQ(table.cells.size(), 3u);
    EXPECT_EQ(table.cells[0].state, Coverage::reliable_native);
    EXPECT_EQ(table.cells[1].state, Coverage::invalid_words);
    EXPECT_EQ(table.cells[1].reason, "overlappingWords");
    // The old ink check uses the later box as denominator. The smaller
    // word is hidden even though it covers less than half the larger one.
    EXPECT_TRUE(table.cells[1].ink_covered);
    EXPECT_EQ(table.cells[2].state, Coverage::confirmed_empty);
    EXPECT_EQ(selection.grid[1][1].words.size(), 2u);
}

TEST(NativeText, RequiresADetachedSignWithinOneTextHeight) {
    const cv::Rect region(10, 10, 120, 60);
    const cv::Rect box(60, 20, 60, 40);
    const GridCell cell{{}, region, {word(box)}};
    const auto covered = [&](int gap, int width, int height) {
        cv::Mat page(80, 140, CV_8U, cv::Scalar(255));
        page(box).setTo(0);
        page(cv::Rect(box.x - gap - width, 38, width, height)).setTo(0);
        return assess_cell(cell, page, page, false);
    };
    const auto sign = covered(1, 6, 3);
    EXPECT_EQ(sign.state, Coverage::incomplete);
    EXPECT_EQ(sign.reason, "detachedSign");
    EXPECT_EQ(covered(39, 6, 3).state, Coverage::incomplete);
    EXPECT_EQ(covered(40, 6, 3).state, Coverage::reliable_native);
    EXPECT_EQ(covered(0, 6, 3).state, Coverage::reliable_native);
    EXPECT_EQ(covered(1, 5, 2).state, Coverage::reliable_native);
    EXPECT_EQ(covered(1, 6, 4).state, Coverage::reliable_native);
}

TEST(NativeText, AllowsExactlyTenPercentClippingAndHalfOverlap) {
    const cv::Rect region(10, 10, 90, 40);
    cv::Mat page(60, 110, CV_8U, cv::Scalar(255));
    page(cv::Rect(10, 20, 26, 10)).setTo(0);
    GridCell cell{{}, region, {word({8, 20, 20, 10}), word({18, 20, 20, 10})}};
    EXPECT_EQ(assess_cell(cell, page, page, false).state, Coverage::reliable_native);
    cell.words.back() = word({17, 20, 20, 10});
    EXPECT_EQ(assess_cell(cell, page, page, false).reason, "overlappingWords");
    cell.words = {word({7, 20, 20, 10}), word({18, 20, 20, 10})};
    const auto clipped = assess_cell(cell, page, page, false);
    EXPECT_EQ(clipped.state, Coverage::invalid_words);
    EXPECT_EQ(clipped.reason, "outsideCell");
}

using Turn = parsing::image::QuarterTurn;
using parsing::process_pdf::detail::native_orientation;

class NativeOrientation : public testing::Test {
  protected:
    cv::Mat page = cv::Mat(300, 720, CV_8U, cv::Scalar(255));
    std::vector<GridCell> cells;

    void add(int row, int column, std::optional<Turn> direction, int count = 1) {
        const cv::Rect region(120 * column, 60 * row, 120, 60);
        cells.push_back({{}, region, {}});
        for (int i = 0; i < count; ++i) {
            const cv::Rect box(region.x + 30 + 14 * i, region.y + 10, 12, 40);
            page(box).setTo(0);
            auto value = word(box);
            value.native_correction = direction;
            cells.back().words.push_back(value);
        }
    }

    auto evidence() const { return native_orientation(cells, page, page, false); }
};

TEST_F(NativeOrientation, EmptyAndUnknownAreNotUprightVotes) {
    EXPECT_FALSE(evidence().correction);
    EXPECT_EQ(evidence().reason, "noNativeWords");
    EXPECT_FALSE(word({1, 1, 10, 20}).native_correction);
    for (int i = 0; i < 6; ++i) add(i / 3, i % 3, std::nullopt);
    const auto result = evidence();
    EXPECT_FALSE(result.correction);
    EXPECT_EQ(result.reason, "noDirection");
    EXPECT_EQ(result.reliable_cells, 0u);
    EXPECT_EQ(result.votes[0], 0u);
}

TEST_F(NativeOrientation, RequiresFiveConsistentCellsAcrossBothAxes) {
    for (int i = 0; i < 4; ++i) add(0, i, Turn::half, 6);
    EXPECT_FALSE(evidence().correction);
    EXPECT_EQ(evidence().reason, "insufficientSupport");
    EXPECT_EQ(evidence().votes[2], 4u);
    add(0, 4, Turn::half);
    EXPECT_FALSE(evidence().correction);
    EXPECT_EQ(evidence().reason, "concentratedSupport");
    add(1, 0, Turn::half);
    EXPECT_EQ(evidence().correction, Turn::half);
}

TEST_F(NativeOrientation, AMinorityVoteCannotSupplyTheMissingColumn) {
    for (int i = 0; i < 5; ++i) add(i, 0, Turn::clockwise);
    add(0, 1, Turn::identity);
    const auto result = evidence();
    EXPECT_EQ(result.mapped_cells, 6u);
    EXPECT_EQ(result.reliable_cells, 6u);
    EXPECT_FALSE(result.correction);
    EXPECT_EQ(result.reason, "concentratedSupport");
}

TEST_F(NativeOrientation, RejectsMixedCellsAndConflictingTablesAtTheAgreementBoundary) {
    for (int i = 0; i < 6; ++i) add(i / 3, i % 3, Turn::counterclockwise);
    add(2, 0, Turn::clockwise, 6);
    add(2, 1, Turn::clockwise);
    add(2, 2, Turn::clockwise, 6);
    cells.back().words.front().native_correction = Turn::identity;
    const auto result = evidence();
    EXPECT_EQ(result.correction, Turn::counterclockwise);
    EXPECT_EQ(result.reliable_cells, 8u);
    EXPECT_THAT(result.votes, testing::ElementsAre(0, 2, 0, 6));
    cells.back().words.front().native_correction = Turn::clockwise;
    EXPECT_FALSE(evidence().correction);
    EXPECT_EQ(evidence().reason, "conflictingDirections");
    for (int c = 0; c < 3; ++c) add(3, c, Turn::clockwise);
    EXPECT_FALSE(evidence().correction);
}

TEST_F(NativeOrientation, VerboseVerticalHeaderCannotOutvoteUprightValues) {
    add(0, 0, Turn::clockwise, 6);
    for (int i = 0; i < 5; ++i) add(1 + i / 3, i % 3, Turn::identity);
    const auto result = evidence();
    EXPECT_EQ(result.correction, Turn::identity);
    EXPECT_THAT(result.votes, testing::ElementsAre(5, 1, 0, 0));
}

TEST_F(NativeOrientation, DisplacedInvisibleAndInvalidWordsCannotVote) {
    for (int i = 0; i < 6; ++i) add(i / 3, i % 3, Turn::half);
    cells[0].words.front().text = "1\xc3";
    cells[1].words.front().text = "1�";
    cells[2].words.front().right = std::numeric_limits<double>::quiet_NaN();
    cells[3].words.front() = cells[4].words.front(); // In another cell.
    auto& displaced = cells[4].words.front();
    displaced.left += 10;
    displaced.right += 10;
    page(cells[5].interior).setTo(255);
    const auto result = evidence();
    EXPECT_FALSE(result.correction);
    EXPECT_EQ(result.reliable_cells, 0u);
    EXPECT_EQ(result.reason, "invalidNativeCoverage");
}

TEST_F(NativeOrientation, IgnoresLeftSignOnlyForDirectionAndUsesAdaptiveInk) {
    for (int i = 0; i < 6; ++i) {
        add(i / 3, i % 3, Turn::clockwise);
        const auto origin = cells.back().interior.tl();
        page(cv::Rect(20, 25, 6, 3) + origin).setTo(0);
    }
    EXPECT_EQ(assess_cell(cells[0], page, page, false).reason, "detachedSign");
    EXPECT_EQ(evidence().correction, Turn::clockwise);
    const cv::Mat white(page.size(), CV_8U, cv::Scalar(255));
    EXPECT_FALSE(native_orientation(cells, white, page, false).correction);
    EXPECT_EQ(native_orientation(cells, white, page, true).correction, Turn::clockwise);
    EXPECT_EQ(assess_cell(cells[0], page, page, false).reason, "detachedSign");
}
} // namespace
