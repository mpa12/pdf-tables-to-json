#include "ocr/cell_quality.h"
#include <gtest/gtest.h>

using namespace parsing::text_layer_pdf;

namespace {
const cv::Rect ink(10, 10, 60, 20);
CellLayout layout() {
    cv::Mat gray(60, 100, CV_8U, cv::Scalar(255));
    gray(ink).setTo(0);
    return analyze_cell(gray, 300).value();
}
Candidate sample(const std::string& text, float confidence, cv::Rect box = ink) {
    Candidate result{tesseract::PSM_SINGLE_LINE, Preparation::Cleaned, {}, {}};
    if (!text.empty()) result.words.push_back({box, text, confidence});
    evaluate(result, layout(), 300);
    return result;
}
} // namespace

TEST(CellQuality, ChecksVisibleInkAndCoordinatesEvenAtHighConfidence) {
    EXPECT_TRUE(sample("", 0).doubtful);
    EXPECT_TRUE(sample("001,25", 32).doubtful);
    EXPECT_FALSE(sample("001,25", 95).doubtful);
    EXPECT_TRUE(sample("001,25", 98, {10, 40, 60, 10}).doubtful);
    EXPECT_TRUE(sample("|001,25", 98).doubtful);
    EXPECT_EQ(sample("Цена", 90).characters, 4u);
    cv::Mat blank(60, 100, CV_8U, cv::Scalar(255));
    EXPECT_FALSE(analyze_cell(blank, 300));
}

TEST(CellQuality, RetainsIndependentInkForBothRetriesAfterReusingThePage) {
    cv::Mat page(80, 140, CV_8U, cv::Scalar(255));
    auto region = page(cv::Rect(20, 10, 100, 60));
    region.row(0).setTo(0);
    region(ink).setTo(0);
    const auto cell = analyze_cell(region, 300);
    ASSERT_TRUE(cell);
    ASSERT_TRUE(cell->border);
    page.setTo(255);
    // The border makes the first pass doubtful, not the two independent crops.
    for (auto pass : {Preparation::Cleaned, Preparation::Gray, Preparation::Otsu}) {
        SCOPED_TRACE(static_cast<int>(pass));
        Candidate reading{tesseract::PSM_SINGLE_LINE, pass, {{ink, "00123", 95}}, {}};
        evaluate(reading, *cell, 300);
        EXPECT_EQ(reading.coverage, 1);
        EXPECT_EQ(reading.doubtful, pass == Preparation::Cleaned);
        EXPECT_EQ(cv::countNonZero(cell->ink), ink.area());
    }
}

TEST(CellQuality, EmptyReadingNeedsAnInteriorGlyphToTriggerRetry) {
    // A lone 12-pixel glyph at 300 dpi needs an eight-pixel inset on every side.
    for (int x : {7, 8}) {
        SCOPED_TRACE(x);
        cv::Mat image(40, 40, CV_8U, cv::Scalar(255));
        image(cv::Rect(x, 10, 8, 12)).setTo(0);
        const auto cell = analyze_cell(image, 300);
        ASSERT_TRUE(cell);
        Candidate missing{cell->mode, Preparation::Cleaned, {}, {}};
        evaluate(missing, *cell, 300);
        EXPECT_EQ(missing.doubtful, x == 8);
    }
}

TEST(CellQuality, PrefersSupportedReadingButKeepsCloseOrConflictingNumbers) {
    const auto weak = sample("001,28", 30);
    const auto strong = sample("001,23", 94);
    EXPECT_EQ(select_candidate({weak, strong, sample("001,23", 90)}), 1u);
    EXPECT_EQ(select_candidate({weak, strong, sample("001,29", 99)}), 0u);
    EXPECT_EQ(select_candidate({sample("001,28", 92), strong, strong}), 0u);
    EXPECT_EQ(select_candidate({sample("", 0), strong, strong}), 1u);
}

TEST(CellQuality, RetryRequiresStrictScoreGainButAcceptsExactCoverageAndScoreFloors) {
    auto first = sample("123", 30);
    auto retry = sample("128", 95);
    first.coverage = retry.coverage = 0.8;
    retry.score = 70;
    first.score = 66; // With agreement, the retry scores 74. An eight-point gain ties.
    EXPECT_EQ(select_candidate({first, retry, retry}), 0u);
    first.score = 65;
    EXPECT_EQ(select_candidate({first, retry, retry}), 1u);
    retry.coverage = 0.79;
    EXPECT_EQ(select_candidate({first, retry, retry}), 0u);
    retry.coverage = 0.8;
    first.score = 60;
    retry.score = 69;
    EXPECT_EQ(select_candidate({first, retry, retry}), 0u);
}

TEST(CellQuality, DoubtStartsBelowMeanConfidenceOrInkCoverageBoundary) {
    EXPECT_FALSE(sample("123", 65, {10, 10, 51, 20}).doubtful);
    EXPECT_TRUE(sample("123", 64, {10, 10, 51, 20}).doubtful);
    EXPECT_TRUE(sample("123", 65, {10, 10, 50, 20}).doubtful);
}

TEST(CellQuality, RejectsTruncatedValuesEvenWithAgreement) {
    const auto weak = sample("AB-0012", 30);
    const auto short_word = sample("AB-012", 99);
    EXPECT_EQ(select_candidate({weak, short_word, short_word}), 0u);
    const auto clipped = sample("AB-0013", 99, {10, 10, 50, 20});
    EXPECT_EQ(select_candidate({weak, clipped, clipped}), 0u);
    EXPECT_EQ(select_candidate({sample("AB-0013", 30, {10, 10, 50, 20}), sample("AB-0012", 95)}),
              1u);
}

TEST(CellQuality, CountsOnlySelectedAcceptedRetriesWithDifferentLiteralText) {
    auto first = sample("00123", 79);
    auto retry = sample("00123", 95);
    retry.preparation = Preparation::Gray;
    EXPECT_FALSE(retry_changed_reading(first, first));
    EXPECT_FALSE(retry_changed_reading(first, retry));
    first.below_confidence = true;
    EXPECT_FALSE(retry_changed_reading(first, retry)); // Confidence alone changed.
    first.text = "00128";
    EXPECT_TRUE(retry_changed_reading(first, retry));
    EXPECT_TRUE(retry_changed_reading(sample("", 0), retry));
    EXPECT_TRUE(retry_changed_reading(sample("123", 30), retry));
    retry.below_confidence = true;
    EXPECT_FALSE(retry_changed_reading(sample("", 0), retry));
    auto empty = sample("", 0);
    empty.preparation = Preparation::Otsu;
    EXPECT_FALSE(retry_changed_reading(first, empty));
}

TEST(CellQuality, KeepsWeakPaleEvidenceButRequiresAConfidentReadingForOutput) {
    auto first = sample("00123", 79);
    first.below_confidence = true;
    const auto shorter = sample("123", 99);
    EXPECT_EQ(select_candidate({first, shorter, shorter}), 0u);
    EXPECT_EQ(select_candidate({first, sample("00123", 88)}), 1u);
    EXPECT_EQ(select_candidate({first, first}), 0u);
}
