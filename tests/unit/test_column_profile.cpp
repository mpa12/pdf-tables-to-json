#include "ocr/column_profile.h"
#include <gtest/gtest.h>

using namespace parsing::text_layer_pdf;

TEST(ColumnProfile, ClassifiesWithoutFormattingValues) {
    for (const auto& [text, type] :
         std::map<std::string, Content>{{"00123", Content::Identifier},
                                        {"1 250,00", Content::Decimal},
                                        {"1 250,00", Content::Decimal},
                                        {"1 250.00", Content::Decimal},
                                        {"12.50", Content::Decimal},
                                        {"-150", Content::Integer},
                                        {"+150", Content::Integer},
                                        {"(125,00)", Content::Decimal},
                                        {"01.02.2025", Content::Date},
                                        {"2025-02-01", Content::Date},
                                        {"1/2/25", Content::Date},
                                        {"15%", Content::Percentage},
                                        {"М8×40", Content::Measurement},
                                        {"1,5 кг", Content::Measurement},
                                        {"АБ-001", Content::Identifier},
                                        {"AБ-001", Content::Identifier},
                                        {"ООО", Content::Text},
                                        {"OOО", Content::Text},
                                        {"−1 250,00 ₽", Content::Currency},
                                        {"$12.50", Content::Currency},
                                        {"-", Content::Unknown},
                                        {"", Content::Unknown},
                                        {"—", Content::Unknown},
                                        {"12 34", Content::Text}})
        EXPECT_EQ(classify(text), type) << text;
}

TEST(ColumnProfile, RequiresIndependentRowsAndRejectsMixedEvidence) {
    ColumnProfile profile;
    profile.observe("Цена", 0);
    profile.observe("-", 1);
    profile.observe("12", 2);
    EXPECT_EQ(profile.type(), Content::Unknown);
    profile.observe("12,50", 3);
    EXPECT_EQ(profile.type(), Content::Decimal);
    profile.observe("ООО", 4);
    EXPECT_EQ(profile.type(), Content::Mixed);
    ColumnProfile text;
    text.observe("ООО", 1);
    text.observe("Company", 2);
    EXPECT_EQ(text.type(), Content::Text);
    EXPECT_FALSE(
        suspect({tesseract::PSM_SINGLE_LINE, Preparation::Cleaned, {}, "ООО"}, Content::Integer));
}

TEST(ColumnProfile, KeepsFirstReadingAtScoreCutoffAndAcceptsOnlyTwoQualifyingRetries) {
    Candidate first{tesseract::PSM_SINGLE_LINE, Preparation::Cleaned, {}, "12B", 3, 1, 85};
    EXPECT_FALSE(suspect(first, Content::Integer));
    first.score = 75;
    EXPECT_TRUE(suspect(first, Content::Integer));
    auto retry = first;
    retry.text = "128";
    retry.score = 85;
    EXPECT_EQ(select_contextual({first, retry}, Content::Integer), 0u);
    EXPECT_EQ(select_contextual({first, retry, retry}, Content::Integer), 1u);
    auto weak = retry;
    weak.score = 84.99;
    EXPECT_EQ(select_contextual({first, retry, weak}, Content::Integer), 0u);
    // The four-point agreement bonus must beat, not tie, the eight-point margin.
    first.score = 81;
    EXPECT_EQ(select_contextual({first, retry, retry}, Content::Integer), 0u);
}

TEST(ColumnProfile, OnlyOneAmbiguousGlyphCanTriggerANumericRetry) {
    Candidate reading{tesseract::PSM_SINGLE_LINE, Preparation::Cleaned, {}, "-001B", 5, 1, 84};
    EXPECT_TRUE(suspect(reading, Content::Integer));
    auto retry = reading;
    retry.score = 96;
    retry.text = "-0018";
    EXPECT_EQ(select_contextual({reading, retry, retry}, Content::Integer), 1u);
    for (const auto* wrong : {"+0018", "-1018", "-0108"}) {
        retry.text = wrong;
        EXPECT_EQ(select_contextual({reading, retry, retry}, Content::Integer), 0u) << wrong;
    }
    for (const auto* text : {"0012", "-0012", "B", "1BB", "", "-"}) {
        reading.text = text;
        EXPECT_FALSE(suspect(reading, Content::Integer)) << text;
    }
}

TEST(ColumnProfile, RequiresTwoStrongImageReadingsAndPreservesLiterals) {
    const Candidate first{
        tesseract::PSM_SINGLE_LINE, Preparation::Cleaned, {}, "-1 2О0,00 ₽", 11, 0.98, 72};
    EXPECT_TRUE(suspect(first, Content::Currency));
    EXPECT_FALSE(suspect(first, Content::Mixed));
    EXPECT_FALSE(suspect(first, Content::Text));
    auto next = first;
    next.score = 96;
    next.text = "-1 200,00 ₽";
    EXPECT_FALSE(suspect(next, Content::Currency));
    EXPECT_EQ(select_contextual({first, next, next}, Content::Currency), 1u);
    auto weak = next;
    weak.score = 71;
    EXPECT_EQ(select_contextual({first, next, weak}, Content::Currency), 0u);
    for (const auto& wrong :
         {"-1 208,00 ₽", "+1 200,00 ₽", "-1 200.00 ₽", "-1 200,00 €", "-1200,00 ₽"}) {
        auto other = next;
        other.text = wrong;
        EXPECT_EQ(select_contextual({first, next, other}, Content::Currency), 0u);
        EXPECT_EQ(select_contextual({first, other, other}, Content::Currency), 0u);
    }
}
