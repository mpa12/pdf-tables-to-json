#include "debug/ocr_labels.h"
#include "debug/table_order.h"
#include "ocr/cell_recognition.h"
#include <gmock/gmock.h>
#include <gtest/gtest.h>

namespace {
using namespace parsing;
using namespace parsing::debug;
using namespace parsing::text_layer_pdf;
using testing::HasSubstr;

Attempt sample(const std::string& value, float confidence = 90) {
    Candidate c{tesseract::PSM_SINGLE_LINE, Preparation::Cleaned, {}, value};
    if (!value.empty()) c.words.push_back({{2, 4, 20, 10}, value, confidence});
    c.score = 12;
    return {c, {}, RetryReason::none};
}

TEST(OcrTrace, SourceDistinguishesFailedRecoveryEmptyLayoutAndRejectedNativeWords) {
    CellTrace cell;
    cell.outcome = Outcome::native;
    EXPECT_EQ(ocr_label(OcrView::source, cell).status, "PDF");
    EXPECT_EQ(ocr_label(OcrView::confidence, cell).color.bgr(), blue.bgr());
    cell.outcome = Outcome::recovery_failed;
    EXPECT_EQ(ocr_label(OcrView::source, cell).status, "no recovery");
    cell.outcome = Outcome::accepted;
    cell.pale = true;
    EXPECT_EQ(ocr_label(OcrView::source, cell).color.bgr(), blue.bgr());
    EXPECT_FALSE(ocr_label(OcrView::source, cell).alert);
    cell.recovered = true;
    cell.native_rejected = true;
    EXPECT_EQ(ocr_label(OcrView::source, cell).color.bgr(), orange.bgr());
    EXPECT_TRUE(ocr_label(OcrView::source, cell).alert);

    cell = {};
    WorkerOcr worker;
    CellStats stats;
    const cv::Mat white(80, 120, CV_8U, cv::Scalar(255));
    const CellRegion region{{10, 10, 80, 50}, false, nullptr, nullptr, 0, &cell};
    EXPECT_TRUE(recognize_cells(white, white, {region}, worker, 300, stats).empty());
    EXPECT_FALSE(worker.initialized());
    EXPECT_EQ(cell.outcome, Outcome::empty_layout);
    EXPECT_TRUE(cell.attempts.empty());
    EXPECT_FALSE(cell.chosen);
    EXPECT_EQ(ocr_label(OcrView::regions, cell).status, "skip: empty layout");
}

TEST(OcrTrace, WordMeanIsNotScoreAndMissingConfidenceIsNotZero) {
    CellTrace cell;
    cell.attempts = {sample("")};
    cell.outcome = Outcome::no_words;
    EXPECT_FALSE(cell.attempts.front().confidence());
    EXPECT_EQ(ocr_label(OcrView::confidence, cell).status, "? unknown");
    EXPECT_TRUE(ocr_label(OcrView::first, cell).alert);
    cell.attempts = {sample("0012", 100)};
    auto& first = cell.attempts.front();
    first.words.push_back({{}, "x", 50});
    EXPECT_EQ(first.confidence(), 75);
    EXPECT_EQ(first.score, 12);
    const auto color = [&](float value) {
        cell.attempts = {sample("0012", value)};
        return ocr_label(OcrView::confidence, cell).color.bgr();
    };
    EXPECT_EQ(color(90), cv::Scalar(42, 102, 0));
    EXPECT_EQ(color(89.99f), cv::Scalar(14, 194, 236));
    EXPECT_EQ(color(75), cv::Scalar(14, 194, 236));
    EXPECT_EQ(color(74.99f), orange.bgr());
    EXPECT_EQ(color(50), orange.bgr());
    EXPECT_EQ(color(49.99f), red.bgr());
    EXPECT_EQ(color(0), red.bgr());
}

TEST(OcrTrace, ShowsOriginalReadingConfirmationChangeAndFinalRejectionSeparately) {
    CellTrace cell;
    cell.outcome = Outcome::accepted;
    cell.chosen = 0;
    cell.attempts = {sample("001,2")};
    const auto label = [&] { return ocr_label(OcrView::retries, cell); };
    EXPECT_EQ(label().status, "no retry");
    cell.attempts.push_back(sample("001,2"));
    EXPECT_EQ(label().status, "confirmed");
    cell.attempts.back().below_confidence = true;
    EXPECT_EQ(label().status, "alternatives rejected");
    cell.attempts.push_back(sample("001,7"));
    cell.chosen = 2;
    EXPECT_EQ(label().status, "changed");
    EXPECT_EQ(label().value, "1: 001,2\n2: 001,2\n*3: 001,7");
    cell.attempts.front().below_confidence = true;
    EXPECT_TRUE(ocr_label(OcrView::first, cell).alert);
    EXPECT_EQ(ocr_label(OcrView::first, cell).value, "001,2");
    EXPECT_FALSE(label().alert);
    cell.chosen = 0;
    cell.outcome = Outcome::rejected;
    EXPECT_TRUE(label().alert);
    EXPECT_THAT(label().status, HasSubstr("rejected"));
}

TEST(OcrTrace, OriginAppliesOnceToUnpaddedCropsAndAlreadyUnscaledWords) {
    Candidate c{tesseract::PSM_SINGLE_BLOCK,
                Preparation::Otsu,
                {{{8, 24, 21, 14}, "Итого:", 87}, {{8, 45, 28, 12}, "001,2", 93}},
                "Итого: 001,2"};
    c.source = {4, 20, 41, 45};
    const Attempt attempt(c, {100, 250}, RetryReason::column);
    EXPECT_EQ(attempt.crop, cv::Rect(104, 270, 41, 45));
    EXPECT_EQ(attempt.words.front().box, cv::Rect(108, 274, 21, 14));
    EXPECT_EQ(attempt.text, "Итого: 001,2");
    EXPECT_EQ(attempt.display_text(), "Итого:\n001,2");
    EXPECT_EQ(attempt.reason, RetryReason::column);
    EXPECT_EQ(attempt.preparation, Preparation::Otsu);
    EXPECT_EQ(attempt.mode, tesseract::PSM_SINGLE_BLOCK);
}

TEST(OcrTrace, PhysicalIdsIncludeUnindexedSkippedCellsAndIgnoreEmptyGroups) {
    const tables_to_json::Grid grid{
        {{{50, 20, 20, 20}, {}, {}}}, {}, {{{50, 0, 20, 20}, {}, {}}, {{0, 0, 50, 20}, {}, {}}}};
    const auto tables = ordered_tables(grid);
    ASSERT_EQ(tables.size(), 2u);
    ASSERT_EQ(tables[0].cells.size(), 2u);
    EXPECT_EQ(tables[0].cells[0], &grid[2][1]);
    EXPECT_EQ(cell_id(tables[0], 0), "P1");
    EXPECT_EQ(cell_id(tables[0], 1), "P2");
}
} // namespace
