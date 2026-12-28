#include "ocr/orientation_samples.h"
#include "tables/table_rotation.h"
#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <opencv2/imgproc.hpp>
#include <set>
#include <stdexcept>

namespace {
using namespace parsing;
using namespace tables_to_json;
using namespace text_layer_pdf;
using testing::ElementsAre;

GridCell cell(cv::Rect box) {
    constexpr double scale = pdf::points_per_pixel(300);
    return {{box.x * scale, box.y * scale, box.width * scale, box.height * scale}, box, {}};
}

// Draw separate hollow glyphs, without relying on installed fonts or OCR.
void run(cv::Mat image, int count = 4, int shade = 0, bool vertical = false) {
    for (int i = 0; i < count; ++i) {
        cv::Rect box(5 + 12 * i, 6, 8, 14);
        if (vertical) box = {box.y, box.x, box.height, box.width};
        image(box).setTo(shade);
        image(box - cv::Size(4, 4) + cv::Point(2, 2)).setTo(255);
    }
}

std::vector<size_t> identities(const std::vector<OrientationSample>& samples) {
    std::vector<size_t> result;
    for (const auto& sample : samples) result.push_back(sample.cell);
    return result;
}

TEST(OrientationSamples, EmptyTinyAndClippedInteriorsOfferNoProbes) {
    cv::Mat page(35, 75, CV_8U, cv::Scalar(255));
    run(page);
    EXPECT_TRUE(orientation_samples({}, page, page, 300).empty());
    const std::vector<GridCell> group{cell({}), cell({0, 0, 4, 4}), cell({-1, 0, 65, 30}),
                                      cell({0, 0, 76, 35}), cell({5, 6, 55, 24})};
    EXPECT_TRUE(orientation_samples(group, page, page, 300).empty());
    EXPECT_THROW((void)orientation_samples(group, page, page, 0), std::invalid_argument);
    EXPECT_THROW((void)orientation_samples(group, page, page.row(0), 300), std::invalid_argument);
    EXPECT_THROW((void)orientation_samples(group, page, cv::Mat(page.size(), CV_8UC3), 300),
                 std::invalid_argument);
}

TEST(OrientationSamples, RejectsSpecksRulesDenseNoiseAndWidelyScatteredMarks) {
    cv::Mat page(6 * 60, 180, CV_8U, cv::Scalar(255));
    std::vector<GridCell> group;
    for (int i = 0; i < 6; ++i) group.push_back(cell({0, i * 60, 180, 60}));
    page.at<uchar>(20, 90) = 0;
    for (int y : {66, 83, 106}) page(cv::Rect(5, y, 170, 3)).setTo(0);
    for (int x : {8, 42, 168}) page(cv::Rect(x, 123, 2, 54)).setTo(0);
    for (int y = 182; y < 238; y += 3)
        for (int x = 2; x < page.cols; x += 3) page.at<uchar>(y, x) = 0;
    page(cv::Rect(4, 244, 170, 48)).setTo(0);
    run(page(group[5].interior), 1);
    run(page(cv::Rect(145, 330, 35, 30)), 1);
    EXPECT_TRUE(orientation_samples(group, page, page, 300).empty());
}

TEST(OrientationSamples, SparseTableKeepsPaleAndMergedCellsOnceAtDifferentResolutions) {
    cv::Mat original(80, 144, CV_8U, cv::Scalar(255));
    run(original, 4, 235);
    run(original.rowRange(40, 80), 6);
    for (int dpi : {150, 300, 600}) {
        SCOPED_TRACE(dpi);
        cv::Mat gray, binary;
        cv::resize(original, gray, {}, dpi / 300., dpi / 300., cv::INTER_NEAREST);
        cv::threshold(gray, binary, 128, 255, cv::THRESH_BINARY);
        const auto clean_gray = gray.clone(), clean_binary = binary.clone();
        const int w = gray.cols / 2, h = gray.rows / 2;
        std::vector<GridCell> group{cell({0, 0, w, h}), cell({w, 0, w, h}), cell({0, h, 2 * w, h})};
        group[2].range = CellRange{1, 0, 1, 2};
        group[1].words.push_back({0, 0, 1, 1, "not visible"});
        auto samples = orientation_samples(group, binary, gray, dpi);
        EXPECT_THAT(identities(samples), ElementsAre(2, 0));
        for (const auto& sample : samples) EXPECT_EQ(sample.crop, group.at(sample.cell).interior);
        EXPECT_EQ(cv::norm(clean_gray, gray, cv::NORM_INF), 0);
        EXPECT_EQ(cv::norm(clean_binary, binary, cv::NORM_INF), 0);
    }
}

TEST(OrientationSamples, SkipsIsolatedAndLowContrastDistractorsBeforeOneUsableCell) {
    cv::Mat gray(40, 240, CV_8U, cv::Scalar(255));
    const std::vector<GridCell> group{cell({0, 0, 80, 40}), cell({80, 0, 80, 40}),
                                      cell({160, 0, 80, 40})};
    cv::rectangle(gray, {5, 5, 70, 30}, 0, 3);
    run(gray(group[1].interior), 6, 250);
    run(gray(group[2].interior), 2);
    cv::Mat binary;
    cv::threshold(gray, binary, 251, 255, cv::THRESH_BINARY);
    EXPECT_THAT(identities(orientation_samples(group, binary, gray, 300)), ElementsAre(2));
}

TEST(OrientationSamples, BatchEndsRespectExhaustionAndTheHardLimit) {
    EXPECT_EQ(orientation_batch_end(0, 0), 0u);
    EXPECT_EQ(orientation_batch_end(0, 3), 3u);
    EXPECT_EQ(orientation_batch_end(8, 10), 10u);
    EXPECT_EQ(orientation_batch_end(10, 10), 10u);
    size_t cursor = 0;
    for (size_t end : {8, 12, 16, 20, 20}) {
        cursor = orientation_batch_end(cursor, 100);
        EXPECT_EQ(cursor, end);
    }
}

TEST(OrientationSamples, LargeGridSpreadsFirstBatchBeyondDenseVerticalHeadersWithOrWithoutRanges) {
    constexpr int side = 32;
    cv::Mat page(side * 108, side * 64, CV_8U, cv::Scalar(255));
    std::vector<GridCell> group;
    for (int y = 0; y < side; ++y) {
        for (int x = 0; x < side; ++x) {
            group.push_back(cell({x * 64, y * 108, 64, 108}));
            run(page(group.back().interior), y == 0 ? 8 : 3, 0, y == 0);
        }
    }
    for (bool indexed : {false, true}) {
        if (indexed) index_cells(group);
        const auto samples = orientation_samples(group, page, page, 300);
        ASSERT_EQ(samples.size(), 20u);
        EXPECT_EQ(identities(samples), identities(orientation_samples(group, page, page, 300)));
        std::set<size_t> seen, rows, columns, quadrants;
        for (size_t i = 0; i < samples.size(); ++i) {
            const size_t id = samples[i].cell;
            EXPECT_TRUE(seen.insert(id).second);
            EXPECT_EQ(samples[i].crop, group.at(id).interior);
            if (i >= 8) continue;
            const auto row = id / side, col = id % side;
            rows.insert(row);
            columns.insert(col);
            quadrants.insert(2 * (row >= side / 2) + (col >= side / 2));
        }
        EXPECT_EQ(rows.size(), 8u);
        EXPECT_EQ(columns.size(), 8u);
        EXPECT_EQ(quadrants.size(), 4u);
        EXPECT_EQ(rows.count(0), 1u);
    }
}

TEST(OrientationSamples, ExactTurnsPreservePhysicalOrderAndCropMappingOnAsymmetricGrid) {
    cv::Mat gray(186, 547, CV_8U, cv::Scalar(255));
    Grid grid(1);
    for (int row = 0; row < 5; ++row) {
        for (int col = 0; col < 7; ++col) {
            if (row == 1 && col == 4) continue;
            auto& current = grid[0].emplace_back(cell({8 + 75 * col, 11 + 32 * row, 74, 30}));
            if ((row + col) % 5)
                run(gray(current.interior), 2 + (row * 3 + col) % 4, col == 2 ? 230 : 0);
        }
    }
    index_cells(grid[0]);
    cv::Mat binary;
    cv::threshold(gray, binary, 128, 255, cv::THRESH_BINARY);
    const auto reference = orientation_samples(grid[0], binary, gray, 300);
    ASSERT_EQ(reference.size(), 20u);
    using image::QuarterTurn;
    for (auto turn : {QuarterTurn::clockwise, QuarterTurn::half, QuarterTurn::counterclockwise}) {
        const auto frame = rotate_table(grid, 0, binary, gray, turn);
        const auto samples = orientation_samples(frame.cells, frame.binary, frame.gray, 300);
        ASSERT_EQ(identities(samples), identities(reference));
        for (size_t i = 0; i < reference.size(); ++i)
            EXPECT_EQ(frame.page_rect(samples[i].crop), reference[i].crop);
    }
}
} // namespace
