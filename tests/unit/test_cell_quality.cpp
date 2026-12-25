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
Candidate sample(std::string text, float confidence, cv::Rect box = ink) {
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

TEST(CellQuality, PrefersSupportedReadingButKeepsCloseOrConflictingNumbers) {
    const auto weak = sample("001,28", 30);
    const auto strong = sample("001,23", 94);
    EXPECT_EQ(select_candidate({weak, strong, sample("001,23", 90)}), 1u);
    EXPECT_EQ(select_candidate({weak, strong, sample("001,29", 99)}), 0u);
    EXPECT_EQ(select_candidate({sample("001,28", 92), strong, strong}), 0u);
    EXPECT_EQ(select_candidate({sample("", 0), strong, strong}), 1u);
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

TEST(CellQuality, KeepsWeakPaleEvidenceButRequiresAConfidentReadingForOutput) {
    auto first = sample("00123", 79);
    first.below_confidence = true;
    const auto shorter = sample("123", 99);
    EXPECT_EQ(select_candidate({first, shorter, shorter}), 0u);
    EXPECT_EQ(select_candidate({first, sample("00123", 88)}), 1u);
    EXPECT_EQ(select_candidate({first, first}), 0u);
}
