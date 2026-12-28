#include "tables/table_rotation.h"
#include <gtest/gtest.h>
#include <stdexcept>
#include <utility>

namespace {
using namespace parsing::tables_to_json;
using parsing::image::QuarterTurn;

TEST(TableRotation, TurnsBothCropsAndFractionalGeometryInTheSameFrame) {
    cv::Mat gray(60, 80, CV_8U, cv::Scalar(242));
    gray.at<uchar>(20, 13) = 71;
    const cv::Mat binary = gray > 128;
    const Grid source{{{{5.75, 8.875, 17.625, 9.5},
                        {13, 20, 30, 15},
                        {{7.25, 10, 12.5, 13.25, "−12,50"}},
                        CellRange{3, 5, 2, 1},
                        {15, 21, 20, 10}}}};
    const cv::Rect crop(11, 17, 36, 20);
    const struct {
        QuarterTurn turn;
        cv::Size size;
        cv::Point mark;
        cv::Rect interior;
        cv::Rect2d bounds, word;
    } cases[] = {{QuarterTurn::identity,
                  {36, 20},
                  {2, 3},
                  {2, 3, 30, 15},
                  {0.25, 0.375, 17.625, 9.5},
                  {1.75, 1.5, 5.25, 3.25}},
                 {QuarterTurn::clockwise,
                  {20, 36},
                  {16, 2},
                  {2, 2, 15, 30},
                  {0.125, 0.25, 9.5, 17.625},
                  {5.25, 1.75, 3.25, 5.25}},
                 {QuarterTurn::half,
                  {36, 20},
                  {33, 16},
                  {4, 2, 30, 15},
                  {0.125, 0.125, 17.625, 9.5},
                  {11, 5.25, 5.25, 3.25}},
                 {QuarterTurn::counterclockwise,
                  {20, 36},
                  {3, 33},
                  {3, 4, 15, 30},
                  {0.375, 0.125, 9.5, 17.625},
                  {1.5, 11, 3.25, 5.25}}};
    for (const auto& test : cases) {
        SCOPED_TRACE(static_cast<int>(test.turn));
        const auto frame = rotate_table(source, 0, binary, gray, test.turn, 144);
        EXPECT_EQ(frame.crop, crop);
        EXPECT_EQ(frame.source_bounds, source[0][0].bounds);
        ASSERT_EQ(frame.gray.size(), test.size);
        ASSERT_EQ(frame.binary.size(), test.size);
        EXPECT_EQ(frame.gray.data == gray(crop).data, test.turn == QuarterTurn::identity);
        EXPECT_EQ(frame.binary.data == binary(crop).data, test.turn == QuarterTurn::identity);
        EXPECT_EQ(frame.gray.at<uchar>(test.mark), 71);
        EXPECT_EQ(frame.binary.at<uchar>(test.mark), 0);
        ASSERT_EQ(frame.cells.size(), 1u);
        const auto& cell = frame.cells.front();
        EXPECT_EQ(cell.bounds, test.bounds);
        EXPECT_EQ(cell.interior, test.interior);
        EXPECT_TRUE(cell.ocr_bounds.empty());
        ASSERT_TRUE(cell.range);
        EXPECT_EQ(cell.range->row, 0u);
        EXPECT_EQ(cell.range->column, 0u);
        ASSERT_EQ(cell.words.size(), 1u);
        const auto& word = cell.words.front();
        EXPECT_EQ(word.text, "−12,50");
        EXPECT_EQ(cv::Rect2d(word.left, word.top, word.right - word.left, word.bottom - word.top),
                  test.word);
        EXPECT_EQ(frame.page_rect(test.interior), source[0][0].interior);
        EXPECT_EQ(frame.page_rect({}), cv::Rect());
        EXPECT_EQ(frame.page_box(test.word), cv::Rect2d(7.25, 10, 5.25, 3.25));
    }
    EXPECT_EQ(source[0][0].ocr_bounds, cv::Rect(15, 21, 20, 10));
}

TEST(TableRotation, ReindexesSpansAndExportsPhysicalCellsRatherThanRaggedColumnIndices) {
    const cv::Mat page(80, 120, CV_8U, cv::Scalar(255));
    Grid source(3);
    source[2] = {
        {{10, 15, 40, 20}, {11, 16, 38, 18}, {{13, 26, 19, 30, "two"}, {13, 18, 19, 22, "one"}}},
        {{50, 15, 20, 20}, {51, 16, 18, 18}, {}},
        {{10, 35, 20, 20}, {11, 36, 18, 18}, {{14, 38, 22, 42, "A"}}},
        {{30, 35, 20, 20}, {31, 36, 18, 18}, {{34, 38, 42, 42, "B"}}},
        {{50, 35, 20, 20}, {51, 36, 18, 18}, {{54, 38, 62, 42, "C"}}}};
    const struct {
        QuarterTurn turn;
        CellRange merged;
        Table expected;
        std::vector<std::vector<size_t>> physical;
    } cases[] = {
        {QuarterTurn::identity,
         {0, 0, 1, 2},
         {{"one\ntwo", ""}, {"A", "B", "C"}},
         {{0, 1}, {2, 3, 4}}},
        {QuarterTurn::clockwise,
         {0, 1, 2, 1},
         {{"A", "two one"}, {"B"}, {"C", ""}},
         {{2, 0}, {3}, {4, 1}}},
        {QuarterTurn::half, {1, 1, 1, 2}, {{"C", "B", "A"}, {"", "two\none"}}, {{4, 3, 2}, {1, 0}}},
        {QuarterTurn::counterclockwise,
         {1, 0, 2, 1},
         {{"", "C"}, {"one two", "B"}, {"A"}},
         {{1, 4}, {0, 3}, {2}}}};
    for (const auto& test : cases) {
        SCOPED_TRACE(static_cast<int>(test.turn));
        std::vector<TableFrame> frames;
        frames.push_back(rotate_table(source, 2, page, page, test.turn, 72));
        const auto& first = frames.front().cells.front();
        ASSERT_TRUE(first.range);
        EXPECT_EQ(first.range->row, test.merged.row);
        EXPECT_EQ(first.range->column, test.merged.column);
        EXPECT_EQ(first.range->rowspan, test.merged.rowspan);
        EXPECT_EQ(first.range->colspan, test.merged.colspan);
        ExportMap mapping;
        const auto tables = export_with_frames(source, frames, &mapping);
        EXPECT_EQ(tables, std::vector<Table>{test.expected});
        ASSERT_EQ(mapping.size(), 1u);
        EXPECT_EQ(mapping.front().group, 2u);
        const auto& rows = mapping.front().rows;
        ASSERT_EQ(rows.size(), test.physical.size());
        for (size_t r = 0; r < rows.size(); ++r) {
            ASSERT_EQ(rows[r].size(), test.physical[r].size());
            for (size_t c = 0; c < rows[r].size(); ++c)
                EXPECT_EQ(rows[r][c], &source[2][test.physical[r][c]]);
        }
    }
}

TEST(TableRotation, ClipsTheUnionOfBoundsAndInteriorsWithoutRequiringRanges) {
    const cv::Mat page(45, 80, CV_8U, cv::Scalar(255));
    Grid source{
        {{{-2, 17, 30, 20}, {0, 15, 30, 25}, {}}, {{15, 25, 30, 25}, {14, 24, 34, 26}, {}}}};
    std::vector<TableFrame> frames;
    frames.push_back(rotate_table(source, 0, page, page, QuarterTurn::clockwise, 72));
    const auto& frame = frames.front();
    EXPECT_EQ(frame.crop, cv::Rect(0, 15, 48, 30));
    EXPECT_EQ(frame.cells[1].interior, cv::Rect(0, 14, 21, 34));
    EXPECT_FALSE(frame.cells[0].range);
    EXPECT_FALSE(frame.cells[1].range);
    EXPECT_EQ(export_with_frames(source, frames), (std::vector<Table>{{{""}, {""}}}));
    EXPECT_THROW((void)rotate_table(source, 0, page, page.row(0), QuarterTurn::half, 72),
                 std::invalid_argument);
    EXPECT_THROW((void)rotate_table(source, 0, page, page, QuarterTurn::half, 0),
                 std::invalid_argument);
}

TEST(TableRotation, RejectsInvisibleCropsAndAmbiguousSourceMappings) {
    const cv::Mat page(50, 50, CV_8U, cv::Scalar(255));
    Grid source{
        {}, {{{60, 4, 20, 20}, {61, 5, 18, 18}, {}}}, {{{5, 5, 20, 20}, {6, 6, 18, 18}, {}}}};
    for (size_t g : {0u, 1u}) {
        EXPECT_THROW((void)rotate_table(source, g, page, page, QuarterTurn::half, 72),
                     std::invalid_argument);
    }
    std::vector<TableFrame> frames;
    for (auto turn : {QuarterTurn::half, QuarterTurn::clockwise})
        frames.push_back(rotate_table(source, 2, page, page, turn, 72));
    EXPECT_THROW((void)export_with_frames(source, frames), std::invalid_argument);
    frames.pop_back();
    frames.front().cells.clear();
    EXPECT_THROW((void)export_with_frames(source, frames), std::invalid_argument);
}

TEST(TableRotation, KeepsLocalFramesIsolatedAndOrdersByOriginalPagePositionAfterMoves) {
    cv::Mat gray(100, 110, CV_8U);
    for (int y = 0; y < gray.rows; ++y) gray.row(y).setTo(y + 64);
    cv::Mat binary = gray > 103;
    const auto original_binary = binary.clone(), original_gray = gray.clone();
    Grid source(5);
    source[0] = {{{10, 60, 20, 30}, {11, 61, 18, 28}, {}}};
    source[2] = {{{65, 10, 30, 20}, {66, 11, 28, 18}, {}}};
    source[4] = {{{10, 10, 30, 20}, {11, 11, 28, 18}, {}}};
    assign_words(source, {{14, 80, 18, 86, "bottom"},
                          {72, 15, 78, 19, "right"},
                          {30, 21, 36, 25, "left"},
                          {15, 40, 23, 45, "outside"}});
    std::vector<TableFrame> frames;
    frames.push_back(rotate_table(source, 0, binary, gray, QuarterTurn::clockwise, 72));
    frames.push_back(rotate_table(source, 4, binary, gray, QuarterTurn::half, 72));
    EXPECT_EQ(frames[0].cells[0].bounds, frames[1].cells[0].bounds);
    ASSERT_EQ(frames[0].cells[0].words.size(), 1u);
    ASSERT_EQ(frames[1].cells[0].words.size(), 1u);
    EXPECT_EQ(frames[0].cells[0].words.front().left, frames[1].cells[0].words.front().left);
    auto moved = std::move(source);
    ExportMap mapping;
    const auto tables = export_with_frames(moved, frames, &mapping);
    EXPECT_EQ(tables, (std::vector<Table>{{{"left"}}, {{"right"}}, {{"bottom"}}}));
    ASSERT_EQ(mapping.size(), 3u);
    EXPECT_EQ(mapping[0].rows.at(0).at(0), &moved[4][0]);
    EXPECT_EQ(mapping[1].rows.at(0).at(0), &moved[2][0]);
    EXPECT_EQ(mapping[2].rows.at(0).at(0), &moved[0][0]);
    frames[0].binary.setTo(17);
    frames[1].gray.setTo(11);
    EXPECT_EQ(cv::norm(binary, original_binary, cv::NORM_INF), 0);
    EXPECT_EQ(cv::norm(gray, original_gray, cv::NORM_INF), 0);
}
} // namespace
