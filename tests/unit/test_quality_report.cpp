#include "quality/report.h"
#include <gtest/gtest.h>

namespace {
using namespace parsing::process_pdf;
using parsing::tables_to_json::Confidence;
using Json = nlohmann::json;

TEST(QualityReport, IncludesRejectedAndRetainedPagesEvenWithoutOutput) {
    ProcessingResult result(2);
    result[0].kept = true;
    std::vector<PageMetrics> pages(2);
    pages[0].components.push_back({Confidence::unlikely});
    pages[1].milliseconds = 2.5;
    const auto report = quality::make_report(result, pages, 2, 4.5);
    EXPECT_EQ(report.at("workers"), 2);
    EXPECT_EQ(report.at("totalMs"), 4.5);
    EXPECT_EQ(report.at("retainedPages"), 1);
    EXPECT_EQ(report.at("exportedTables"), 0);
    EXPECT_EQ(report.at("result"), Json::array());
    const auto& details = report.at("pages");
    ASSERT_EQ(details.size(), 2u);
    EXPECT_EQ(details[0].at("sourcePage"), 1);
    EXPECT_EQ(details[0].at("retainedPage"), 1);
    EXPECT_EQ(details[0].at("kept"), true);
    EXPECT_EQ(details[0].at("status"), "retainedEmpty");
    EXPECT_EQ(details[1].at("status"), "rejected");
    EXPECT_EQ(details[1].at("textLayer"), nullptr);
    EXPECT_EQ(details[1].at("coverage"), nullptr);
    EXPECT_EQ(report.at("textSourcePages").at("none"), 2);
    EXPECT_EQ(report.at("retainedEmptyPages"), 1);
    EXPECT_EQ(report.at("rejectedPages"), 1);
    EXPECT_EQ(details[0].at("gridMethod"), "fixed");
    EXPECT_EQ(details[0].at("components").at(0).at("confidence"), "unlikely");
    EXPECT_EQ(details[0].at("exportedTables"), 0);
    EXPECT_EQ(details[1].at("sourcePage"), 2);
    EXPECT_EQ(details[1].at("retainedPage"), nullptr);
    EXPECT_EQ(details[1].at("kept"), false);
    EXPECT_EQ(details[1].at("gridMethod"), nullptr);
    EXPECT_EQ(details[1].at("components"), Json::array());
    EXPECT_EQ(details[1].at("ms"), 2.5);
    EXPECT_EQ(details[1].at("omittedNativeWords"), 0);
    EXPECT_EQ(details[1].at("detectedCells"), 0);
    EXPECT_EQ(details[1].at("exportedCells"), 0);
}

TEST(QualityReport, SumsSourceCountersSeparatelyFromRaggedExportAndRetainedIndices) {
    ProcessingResult result(4);
    result[0].kept = result[2].kept = result[3].kept = true;
    result[2].tables = {{{"Title"}, {"", "001"}}, {{"42"}}};
    result[2].stats.omitted_words = 2;
    result[3].tables = {{{"123", "456"}}};
    result[3].stats.omitted_words = 1;
    std::vector<PageMetrics> pages(4);
    auto& p = pages[2];
    p.adaptive = true;
    p.detected_cells = 5;
    p.components.push_back({Confidence::ambiguous, 1});
    p.components.push_back({Confidence::strong, 4, 3});
    p.components.back().support = 0.875;
    p.components.back().open_fraction = 0.125;
    p.native_cells = 2;
    p.skipped_empty = 1;
    p.ocr_calls = 5;
    p.ocr_retries = 3;
    p.retried_cells = 2;
    p.changed_retry_cells = 1;
    p.recovered_pale_cells = 2;
    p.recognized_pale_cells = 1;
    p.accepted_ocr_cells = 1;
    p.grid_decision.fallback = "adaptiveEvidence";
    pages[3].grid_decision.lightweight = true;
    pages[3].detected_cells = 2;
    pages[3].native_cells = 1;
    pages[3].ocr_calls = 2;
    pages[3].ocr_retries = 1;
    pages[3].retried_cells = 1;
    const auto report = quality::make_report(result, pages, 4, 12.5);
    const auto& page = report.at("pages").at(2);
    EXPECT_EQ(page.at("sourcePage"), 3);
    EXPECT_EQ(page.at("retainedPage"), 2);
    EXPECT_EQ(page.at("gridMethod"), "adaptive");
    EXPECT_EQ(page.at("textSource"), "mixed");
    EXPECT_EQ(page.at("gridFallback"), "adaptiveEvidence");
    const auto& failed = report.at("pages").at(3);
    EXPECT_EQ(failed.at("gridPath"), "light");
    EXPECT_EQ(failed.at("gridFallback"), nullptr);
    EXPECT_EQ(failed.at("textSource"), "native"); // No accepted OCR words.
    EXPECT_EQ(failed.at("ocrCells"), 1);
    EXPECT_EQ(report.at("lightPages"), 1);
    EXPECT_EQ(report.at("fullPages"), 3);
    EXPECT_EQ(report.at("fallbackPages"), 1);
    EXPECT_EQ(page.at("components").at(0).at("confidence"), "ambiguous");
    EXPECT_EQ(page.at("components").at(1), Json::parse(R"({"confidence":"strong",
        "cells":4,"sharedBorders":3,"support":0.875,"openFraction":0.125})"));
    EXPECT_EQ(page.at("detectedCells"), 5);
    EXPECT_EQ(page.at("exportedTables"), 2);
    EXPECT_EQ(page.at("exportedCells"), 4);
    EXPECT_EQ(page.at("omittedNativeWords"), 2);
    EXPECT_EQ(report.at("retainedPages"), 3);
    EXPECT_EQ(report.at("result"), Json::parse(R"([
        {"page":2,"table":[["Title"],["","001"]]},
        {"page":2,"table":[["42"]]}, {"page":3,"table":[["123","456"]]}])"));
    const Json expected = {{"detectedCells", 7},      {"exportedTables", 3},
                           {"exportedCells", 6},      {"omittedNativeWords", 3},
                           {"ocrCalls", 7},           {"acceptedOcrCells", 1},
                           {"ocrCells", 3},           {"skippedCells", 1},
                           {"ocrRetries", 4},         {"retriedCells", 3},
                           {"nativeCells", 3},        {"skippedEmpty", 1},
                           {"recoveredPaleCells", 2}, {"recognizedPaleCells", 1},
                           {"changedRetryCells", 1}};
    for (const auto& [key, count] : expected.items()) {
        SCOPED_TRACE(key);
        size_t sum = 0;
        for (const auto& detail : report.at("pages")) sum += detail.at(key).get<size_t>();
        EXPECT_EQ(sum, count);
        EXPECT_EQ(report.at(key), count);
    }
}
TEST(QualityReport, ScoresPhysicalGroupsNotExportOrderAndSeparatesControlsAndMissingTables) {
    using Turn = parsing::image::QuarterTurn;
    ProcessingResult result(3);
    result[1].kept = result[2].kept = true;
    std::vector<PageMetrics> pages(3);
    detail::TableOrientation native, ocr, unknown;
    native.method = detail::OrientationMethod::native;
    native.correction = Turn::identity;
    ocr.correction = Turn::half;
    ocr.probe_calls = 16;
    pages[1].orientations = {{7, {0, 100, 40, 50}, ocr, 2.5}, {5, {0, 0, 40, 50}, native, 1}};
    pages[1].probe_calls = 16;
    pages[2].orientations = {{1, {0, 0, 40, 50}, unknown, 3},
                             {2, {0, 100, 40, 50}, unknown, 0},
                             {3, {100, 0, 40, 50}, ocr, 1},
                             {4, {200, 0, 40, 50}, unknown, 0}};
    pages[2].probe_calls = 16;
    const auto labels = Json::parse(R"([
      {"sourcePage":1,"id":"a","center":[20,25],"informative":true,"correctionCW":90},
      {"sourcePage":2,"id":"a","center":[20,25],"informative":true,"correctionCW":0},
      {"sourcePage":2,"id":"b","center":[20,125],"informative":true,"correctionCW":180},
      {"sourcePage":3,"id":"a","center":[20,25],"informative":true,"correctionCW":270},
      {"sourcePage":3,"id":"c","center":[20,125],"informative":false,"correctionCW":0},
      {"sourcePage":3,"id":"d","center":[120,25],"informative":true,"correctionCW":0}])");
    const auto report = quality::make_report(result, pages, 2, 10, &labels);
    const auto& page = report.at("pages").at(1);
    EXPECT_EQ(page.at("orientationMs"), 3.5);
    EXPECT_EQ(page.at("probeCalls"), 16);
    EXPECT_EQ(page.at("uprightTables"), 1);
    EXPECT_EQ(page.at("orientations").at(0).at("group"), 7);
    EXPECT_EQ(report.at("orientationMs"), 7.5);
    EXPECT_EQ(report.at("nativeDecisions"), 1);
    EXPECT_EQ(report.at("correctedTables"), 2);
    EXPECT_EQ(report.at("undeterminedTables"), 3);
    EXPECT_EQ(report.at("probeCalls"), 32);
    EXPECT_EQ(report.at("ocrCalls"), 0);
    const auto& score = report.at("orientationQuality");
    EXPECT_EQ(score.at("missingTables"), 1);
    EXPECT_EQ(score.at("extraTables"), 1);
    EXPECT_EQ(score.at("ambiguous").at("undetermined"), 1);
    EXPECT_EQ(score.at("informative").at("expected"), 5);
    EXPECT_EQ(score.at("informative").at("accuracy"), 0.4);
    EXPECT_EQ(score.at("informative").at("undeterminedRate"), 0.25);
    EXPECT_EQ(score.at("falseRotationRate"), 0.5);
    EXPECT_DOUBLE_EQ(score.at("correctionRate").get<double>(), 1. / 3);
    EXPECT_EQ(score.at("byCorrectionCW").at("180").at("correct"), 1);
}

TEST(QualityReport, DoesNotInferLabelsOrDivideByEmptySets) {
    const auto plain = quality::make_report({}, {}, 1, 0);
    EXPECT_FALSE(plain.contains("orientationQuality"));
    EXPECT_EQ(plain.at("orientationMs"), 0);
    const auto empty = Json::array();
    const auto score = quality::make_report({}, {}, 1, 0, &empty).at("orientationQuality");
    EXPECT_EQ(score.at("informative").at("accuracy"), nullptr);
    EXPECT_EQ(score.at("informative").at("undeterminedRate"), nullptr);
    EXPECT_EQ(score.at("falseRotationRate"), nullptr);
    EXPECT_EQ(score.at("correctionRate"), nullptr);
    const auto malformed = Json::array({{{"sourcePage", 1}, {"id", "a"}}});
    EXPECT_THROW((void)quality::make_report({}, {}, 1, 0, &malformed), std::exception);
}
} // namespace
