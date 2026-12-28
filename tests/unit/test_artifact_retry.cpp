#include "ocr/artifact_retry.h"
#include <gtest/gtest.h>
#include <opencv2/imgproc.hpp>

namespace {
using namespace parsing::text_layer_pdf;

TEST(ArtifactRetry, NeedsInteriorInkOnTheAffectedLineNotTheFirstReadingBox) {
    cv::Mat clean(110, 200, CV_8U, cv::Scalar(255));
    const cv::Rect glyph(50, 20, 15, 24);
    clean(glyph).setTo(0);
    clean(cv::Rect(130, 65, 15, 24)).setTo(0);
    const auto layout = analyze_cell(clean, 300);
    ASSERT_TRUE(layout);
    ASSERT_TRUE(layout->multiline);
    for (const cv::Rect stripe : {cv::Rect(1, 0, 5, 110), cv::Rect(90, 0, 6, 110),
                                  cv::Rect(0, 48, 200, 8), cv::Rect(53, 65, 6, 30)}) {
        auto gray = clean.clone();
        gray(stripe).setTo(155);
        EXPECT_TRUE(artifact_evidence(*layout, gray, clean, 300).empty());
    }
    EXPECT_TRUE(artifact_evidence(*layout, clean, clean, 300).empty());
    for (const cv::Rect stripe : {cv::Rect(53, 0, 6, 110), cv::Rect(0, 30, 200, 6)}) {
        auto gray = clean.clone();
        // Black stays black under the shadow, only adjacent paper changes.
        cv::min(gray(stripe), 155, gray(stripe));
        const auto evidence = artifact_evidence(*layout, gray, clean, 300);
        ASSERT_EQ(evidence.size(), 1u);
        EXPECT_FALSE((evidence.front() & glyph).empty());
    }
}

std::vector<Candidate> readings(const std::string& first, const std::string& other) {
    std::vector<Candidate> result;
    for (const auto prep : {Preparation::Cleaned, Preparation::Gray, Preparation::Corrected}) {
        const bool original = prep == Preparation::Cleaned;
        const auto& text = original ? first : other;
        const cv::Rect box = original ? cv::Rect(70, 10, 20, 30) : cv::Rect(50, 10, 40, 30);
        Candidate c{
            tesseract::PSM_SINGLE_BLOCK,
            prep,
            {{{10, 10, 30, 30}, "ID", 95}, {box, text, 92}, {{20, 60, 120, 26}, "ABC.", 95}},
            "ID " + text + " ABC."};
        c.words[1].symbols = {{50, 10, 19, 30}, {70, 10, 20, 30}};
        c.score = original ? 94.5 : prep == Preparation::Gray ? 95 : 96;
        c.coverage = original ? 0.94 : 0.99;
        result.push_back(c);
    }
    return result;
}

const std::vector<cv::Rect> evidence{{51, 18, 5, 15}};
TEST(ArtifactRetry, SupportsHighScoreCorrectionWithoutPatchingOrRequiringFirstBoxOverlap) {
    auto attempts = readings("80", "30");
    EXPECT_EQ(select_artifact(attempts, evidence, true).chosen, 2u);
    attempts[1].score = 97;
    EXPECT_EQ(select_artifact(attempts, evidence, true).chosen, 1u);
    EXPECT_EQ(select_artifact(readings("80", "80"), evidence, true).chosen, 0u);
    EXPECT_EQ(select_artifact(readings("30", "80"), evidence, true).chosen, 2u);
    EXPECT_EQ(select_artifact(readings("БВ", "БВ"), evidence, true).chosen, 0u);
    EXPECT_EQ(select_artifact(readings("БВ", "ЬВ"), evidence, true).chosen, 2u);
}

TEST(ArtifactRetry, RequiresIndependentAgreementAndLocalEvidence) {
    auto attempts = readings("80", "30");
    EXPECT_EQ(select_artifact(attempts, evidence, false).chosen, 0u);
    EXPECT_EQ(select_artifact(attempts, {{72, 18, 5, 15}}, true).chosen, 0u);
    EXPECT_EQ(select_artifact(readings("80", "83"), evidence, true).chosen, 0u);
    EXPECT_EQ(select_artifact(attempts, {{50, 62, 6, 22}}, true).chosen, 0u);
    EXPECT_EQ(select_artifact(attempts, {{134, 10, 6, 20}}, true).chosen, 0u);
    attempts[2] = readings("80", "60").back();
    EXPECT_EQ(select_artifact(attempts, evidence, true).chosen, 0u);
    attempts[2] = readings("80", "80").back();
    EXPECT_EQ(select_artifact(attempts, evidence, true).chosen, 0u);
}

TEST(ArtifactRetry, ProtectsSignsPunctuationRowsAndUnrelatedWords) {
    for (const auto& text : {"-80", "−80", "80%", "8.0", "8,0", "8+", "80.", "81"}) {
        SCOPED_TRACE(text);
        EXPECT_EQ(select_artifact(readings(text, "30"), evidence, true).chosen, 0u);
    }
    EXPECT_EQ(select_artifact(readings("-0", "30"), evidence, true).chosen, 0u);
    auto attempts = readings("80", "30");
    for (auto i : {1, 2}) attempts[i].words[2].box.y = 10;
    EXPECT_EQ(select_artifact(attempts, evidence, true).chosen, 0u);
    for (auto i : {1, 2}) attempts[i].words.pop_back();
    EXPECT_EQ(select_artifact(attempts, evidence, true).chosen, 0u);
    attempts = readings("80", "30");
    for (auto i : {1, 2}) attempts[i].words[2].text = "ABD.";
    EXPECT_EQ(select_artifact(attempts, evidence, true).chosen, 0u);
}

TEST(ArtifactRetry, ChecksBothAlternativesAndPreservesPaleGate) {
    for (auto i : {1, 2}) {
        auto attempts = readings("80", "30");
        attempts[i].below_confidence = true;
        EXPECT_EQ(select_artifact(attempts, evidence, true).chosen, 0u);
        attempts[i].below_confidence = false;
        attempts[i].coverage = 0.87;
        EXPECT_EQ(select_artifact(attempts, evidence, true).chosen, 0u);
        attempts[i].coverage = 0.99;
        attempts[i].words[1].confidence = 55;
        EXPECT_EQ(select_artifact(attempts, evidence, true).chosen, 0u);
    }
    auto attempts = readings("80", "80");
    attempts[0].below_confidence = true;
    EXPECT_NE(select_artifact(attempts, evidence, true).chosen, 0u);
}
} // namespace
