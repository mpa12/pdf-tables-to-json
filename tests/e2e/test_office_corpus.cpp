#include "debug/metrics.h"
#include "pipeline/grid_selection.h"
#include "pipeline/page_processing.h"
#include "quality/compare.h"
#include "quality/office_fixture.h"
#include "quality/report.h"
#include "support/working_directory.h"
#include <gtest/gtest.h>
#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <sstream>

namespace {
using namespace parsing::process_pdf;
using nlohmann::json;

class OfficeCorpus : public testing::Test {
  protected:
    test_support::WorkingDirectory directory;
    void SetUp() override { quality::write_office_fixture("sample"); }
};

TEST_F(OfficeCorpus, FindsTheDrawnBoundariesBeforeReadingText) {
    detail::DocumentReader document("sample/ruled.pdf");
    ASSERT_EQ(document.page_count(), 5);
    // PDF point coordinates, including the spanning header and the empty cell.
    const std::vector<cv::Rect2d> main{{20, 50, 450, 60},   {20, 110, 150, 70}, {170, 110, 150, 70},
                                       {320, 110, 150, 70}, {20, 180, 150, 70}, {170, 180, 150, 70},
                                       {320, 180, 150, 70}};
    for (int page = 1; page < document.page_count(); ++page) {
        SCOPED_TRACE(page + 1);
        auto expected = main;
        if (page == 1) {
            expected.push_back({20, 280, 225, 60});
            expected.push_back({245, 280, 225, 60});
        }
        const auto selected = detail::select_grid(document.grayscale(page));
        size_t count = 0;
        for (const auto& group : selected.grid) {
            count += group.size();
            for (const auto& cell : group) {
                const auto& box = cell.bounds;
                const auto match =
                    std::find_if(expected.begin(), expected.end(), [&](const auto& r) {
                        return cv::norm(box.tl() - r.tl()) <= 0.75 &&
                               cv::norm(box.br() - r.br()) <= 0.75;
                    });
                ASSERT_NE(match, expected.end()) << box;
                expected.erase(match);
            }
        }
        EXPECT_TRUE(expected.empty()) << "Found " << count << " cells";
    }
}

void check_word_evidence(const std::vector<PageMetrics>& pages) {
    ASSERT_EQ(pages.size(), 5u);
    EXPECT_FALSE(pages[0].text_layer);
    for (size_t i = 1; i < pages.size(); ++i) {
        SCOPED_TRACE(i + 1);
        ASSERT_TRUE(pages[i].text_layer);
        const auto& layer = *pages[i].text_layer;
        EXPECT_EQ(layer.page.quality(),
                  i == 2 ? WordQuality::absent : WordQuality::potentially_usable);
        EXPECT_EQ(layer.assigned.quality(),
                  i == 2 || i == 3 ? WordQuality::absent : WordQuality::potentially_usable);
        EXPECT_EQ(layer.page.usable, layer.assigned.usable + (i == 3 ? 1u : 0u));
    }
    EXPECT_GE(pages[1].text_layer->assigned.usable, 8u);
    EXPECT_EQ(pages[4].text_layer->assigned.usable, 4u);
}

TEST_F(OfficeCorpus, SelectsRuledPagesAndReadsTheSameVisibleValuesAcrossLayers) {
    std::vector<PageMetrics> pages;
    const auto result = measure_pdf("sample/ruled.pdf", 2, pages);
    ASSERT_EQ(result.size(), 5u);
    ASSERT_EQ(pages.size(), result.size());
    EXPECT_FALSE(result[0].kept);
    for (size_t i = 1; i < result.size(); ++i) {
        SCOPED_TRACE(i + 1);
        EXPECT_TRUE(result[i].kept);
        EXPECT_EQ(pages[i].detected_cells, i == 1 ? 9u : 7u);
        EXPECT_EQ(result[i].tables.size(), i == 1 ? 2u : 1u);
        EXPECT_EQ(pages[i].skipped_empty, 1u);
    }
    check_word_evidence(pages);
    const std::vector<size_t> native{0, 8, 0, 0, 3}, calls{0, 0, 6, 6, 3};
    for (size_t i = 0; i < pages.size(); ++i) {
        EXPECT_EQ(pages[i].native_cells, native[i]);
        EXPECT_EQ(pages[i].ocr_calls, calls[i]);
        EXPECT_EQ(pages[i].coverage.size(), result[i].tables.size());
        size_t reliable = 0, missing = 0, empty = 0;
        for (const auto& table : pages[i].coverage) {
            reliable += table.count(Coverage::reliable_native);
            missing += table.count(Coverage::missing_text);
            empty += table.count(Coverage::confirmed_empty);
        }
        EXPECT_EQ(reliable, native[i]);
        EXPECT_EQ(missing, calls[i]);
        EXPECT_EQ(empty, i == 0 ? 0u : 1u);
        EXPECT_EQ(pages[i].ocr_retries, 0u);
    }
    EXPECT_EQ(result[3].stats.omitted_words, 1u);
    const auto measurement = quality::make_report(result, pages, 2, 0);
    EXPECT_EQ(measurement.at("textSourcePages"),
              json::parse(R"({"none":1,"native":1,"ocr":2,"mixed":1})"));
    EXPECT_EQ(measurement.at("coverage").at("reliableNative"), 11);
    EXPECT_EQ(measurement.at("coverage").at("missingText"), 15);
    EXPECT_EQ(measurement.at("coverage").at("confirmedEmpty"), 4);
    EXPECT_EQ(measurement.at("acceptedOcrCells"), 15);
    const auto& details = measurement.at("pages");
    EXPECT_EQ(details[3].at("textLayer").at("page").at("quality"), "potentiallyUsable");
    EXPECT_EQ(details[3].at("textLayer").at("assigned").at("quality"), "absent");
    EXPECT_EQ(details[3].at("textSource"), "ocr");
    EXPECT_EQ(details[3].at("mappedWords"), 0);
    EXPECT_EQ(details[4].at("mappedWords"), 4);
    for (const auto& page : details) {
        EXPECT_EQ(page.at("nativeCells").get<size_t>() + page.at("ocrCells").get<size_t>() +
                      page.at("skippedCells").get<size_t>(),
                  page.at("detectedCells"));
        EXPECT_EQ(page.at("ocrCalls").get<size_t>() - page.at("ocrRetries").get<size_t>(),
                  page.at("ocrCells"));
        EXPECT_EQ(page.at("textMode"), "automatic");
        EXPECT_TRUE(page.at("stageMs").at("render").is_number());
        EXPECT_TRUE(page.at("stageMs").at("grid").is_number());
    }
    const auto& actual = measurement.at("result");
    const auto truth = json::parse(std::ifstream("sample/retained.json"));
    const auto report = quality::compare(truth, actual);
    EXPECT_EQ(report.at("correctStructureTables"), 5);
    EXPECT_EQ(report.at("filledEmptyCells"), 0);
    EXPECT_EQ(actual, truth) << report.at("differences").dump(2);
}

TEST_F(OfficeCorpus, RoutesEachPhysicalCellInExportOrderIncludingTheSpanningHeader) {
    using namespace parsing;
    struct Sources final : debug::PageObserver {
        std::vector<std::string> tables;
        size_t attempted_cells = 0, retries = 0;
        debug::MetricTotals totals;
        void page_finished(const PageResult& result, const PageMetrics& metrics) override {
            (void)totals.add(result, metrics);
        }
        void grid_selected(int, const cv::Mat&, const debug::GridTrace&,
                           const detail::GridSelection&) override {}
        void borders_ready(const cv::Mat&, const cv::Mat&) override {}
        void cells_read(const cv::Mat&, const tables_to_json::Grid&,
                        const debug::CellTraces&) override {}
        void cells_exported(const tables_to_json::Grid&, const debug::CellTraces& cells,
                            const tables_to_json::ExportMap& mapping,
                            const std::vector<tables_to_json::Table>&) override {
            for (const auto& table : mapping) {
                auto& sources = tables.emplace_back();
                for (const auto& row : table.rows) {
                    for (const auto* cell : row) {
                        const auto& trace = cells.at(cell);
                        if (!trace.attempts.empty()) {
                            EXPECT_EQ(trace.outcome, debug::Outcome::accepted);
                            EXPECT_FALSE(cell->ocr_bounds.empty());
                            ++attempted_cells;
                            retries += trace.attempts.size() - 1;
                            sources += 'O';
                        } else {
                            EXPECT_TRUE(cell->ocr_bounds.empty());
                            if (trace.outcome == debug::Outcome::native) {
                                sources += 'N';
                            } else {
                                EXPECT_EQ(trace.outcome, debug::Outcome::confirmed_empty);
                                sources += '-';
                            }
                        }
                    }
                }
            }
        }
    } capture;
    std::vector<PageMetrics> pages;
    const auto result =
        process_pdf::detail::process_with_observer("sample/ruled.pdf", capture, &pages);
    // N: PDF word, O: attempted OCR, -: confirmed blank. The heading is outside the grid.
    EXPECT_EQ(capture.tables,
              (std::vector<std::string>{"NNN-NNN", "NN", "OOO-OOO", "OOO-OOO", "NNO-NOO"}));
    EXPECT_EQ(capture.attempted_cells, 15u);
    EXPECT_EQ(capture.retries, 0u);
    const auto truth = json::parse(std::ifstream("sample/retained.json"));
    EXPECT_EQ(quality::make_report(result, pages, 1, 0).at("result"), truth);

    const auto parallel = measure_pdf("sample/ruled.pdf", 4, pages, TextMode::automatic);
    const auto report = quality::make_report(parallel, pages, 4, 0);
    EXPECT_EQ(report.at("result"), truth);
    // Compare all document counters independently of the text and variable timings.
    for (const auto& [key, count] : capture.totals.summary().items())
        EXPECT_EQ(report.at(key), count) << key;
}

TEST_F(OfficeCorpus, NativePreservesOnlyMappedWordsAcrossWorkers) {
    const auto expected = json::parse(R"([
        {"page":1,"table":[["Цена"],["0012","-12,50",""],["Москва\nРоссия","1 234,56","789"]]},
        {"page":1,"table":[["Итого","42"]]},
        {"page":2,"table":[[""],["","",""],["","",""]]},
        {"page":3,"table":[[""],["","",""],["","",""]]},
        {"page":4,"table":[["Цена"],["0012","",""],["Москва\nРоссия","",""]]}
    ])");
    const std::vector<size_t> detected{0, 9, 7, 7, 7}, native{0, 8, 0, 0, 3};
    for (size_t workers : {1, 4}) {
        SCOPED_TRACE(workers);
        std::vector<PageMetrics> pages;
        const auto result = measure_pdf("sample/ruled.pdf", workers, pages, TextMode::native);
        ASSERT_EQ(pages.size(), detected.size());
        check_word_evidence(pages);
        const auto report = quality::make_report(result, pages, workers, 0);
        EXPECT_EQ(report.at("noMappedWords"), 19);
        EXPECT_EQ(report.at("skippedCells"), 19);
        EXPECT_EQ(report.at("skippedEmpty"), 0);
        for (const auto& page : report.at("pages")) {
            EXPECT_EQ(page.at("textMode"), "native");
            EXPECT_EQ(page.at("stageMs").at("coverage"), 0);
            EXPECT_EQ(page.at("stageMs").at("reading"), 0);
            EXPECT_EQ(page.at("coverage"), nullptr);
        }
        ASSERT_EQ(result.size(), pages.size());
        for (size_t i = 0; i < pages.size(); ++i) {
            SCOPED_TRACE(i);
            EXPECT_EQ(result[i].kept, i != 0);
            EXPECT_EQ(result[i].stats.omitted_words, i == 3 ? 1u : 0u);
            EXPECT_EQ(pages[i].detected_cells, detected[i]);
            EXPECT_EQ(pages[i].native_cells, native[i]);
            EXPECT_TRUE(pages[i].coverage.empty());
            EXPECT_EQ(pages[i].no_mapped_words, detected[i] - native[i]);
            EXPECT_EQ(pages[i].skipped_empty, 0u);
            EXPECT_EQ(pages[i].recovered_pale_cells, 0u);
            EXPECT_EQ(pages[i].ocr_calls, 0u);
            EXPECT_EQ(pages[i].ocr_retries, 0u);
            EXPECT_EQ(pages[i].retried_cells, 0u);
        }
        const auto plain = process_pdf("sample/ruled.pdf", workers, TextMode::native);
        for (const auto* run : {&plain, &result}) {
            std::ostringstream out;
            write_result(out, *run);
            EXPECT_EQ(json::parse(out.str()), expected);
        }
    }
    EXPECT_FALSE(fs::exists("output"));
}

TEST_F(OfficeCorpus, NativeWorksWithoutLanguageDataInAChildProcess) {
    ASSERT_TRUE(fs::create_directory("empty-models"));
    ASSERT_EXIT(
        {
            if (setenv("TESSDATA_PREFIX", fs::absolute("empty-models").c_str(), 1)) std::_Exit(1);
            const auto result = process_pdf("sample/ruled.pdf", 2, TextMode::native);
            if (result.at(2).tables.at(0).at(1).at(0) != "" ||
                result.at(4).tables.at(0).at(1).at(0) != "0012")
                std::_Exit(2);
            // Positive control: the same scan must need a working engine in auto mode.
            try {
                (void)process_pdf("sample/ruled.pdf");
            } catch (const std::runtime_error& error) {
                if (std::string(error.what()).find("Cannot initialize OCR") != std::string::npos)
                    std::_Exit(0);
            }
            std::_Exit(3);
        },
        testing::ExitedWithCode(0), "");
}

TEST_F(OfficeCorpus, StandaloneReadsOnlySelectableCellsAndUsesSourcePages) {
    parsing::tables_to_json::process_pdf("sample/ruled.pdf");
    std::ifstream input("output/json_docs/ruled.json");
    ASSERT_TRUE(input);
    const auto actual = json::parse(input);
    const auto visible = json::parse(std::ifstream("sample/source.json"));
    const auto report = quality::compare(visible, actual);
    EXPECT_EQ(report.at("correctStructureTables"), 5) << report.dump();
    ASSERT_EQ(actual.size(), 5u);
    EXPECT_EQ(actual[0], visible[0]);
    EXPECT_EQ(actual[1], visible[1]);
    for (size_t i : {2, 3}) {
        EXPECT_EQ(actual[i].at("page"), i + 1);
        for (const auto& row : actual[i].at("table"))
            for (const auto& cell : row) EXPECT_EQ(cell, "");
    }
    EXPECT_EQ(actual[4].at("page"), 5);
    const auto& partial = actual[4].at("table");
    for (size_t row = 0; row < partial.size(); ++row) {
        EXPECT_EQ(partial.at(row).at(0), visible[4].at("table").at(row).at(0));
        for (size_t col = 1; col < partial.at(row).size(); ++col)
            EXPECT_EQ(partial.at(row).at(col), "");
    }
}

TEST_F(OfficeCorpus, TracksBorderlessExampleSeparatelyFromRuledTables) {
    const auto truth = json::parse(std::ifstream("sample/borderless.json"));
    std::vector<PageMetrics> pages;
    const auto result = measure_pdf("sample/borderless.pdf", 1, pages);
    const auto actual = quality::make_report(result, pages, 1, 0).at("result");
    const auto report = quality::compare(truth, actual);
    // The ruled path currently misses this table. Keep its visible labels for future recovery.
    RecordProperty("missedTables", report.at("missedTables").get<int>());
    EXPECT_TRUE(actual.empty()) << report.dump();
    EXPECT_FALSE(pages.at(0).text_layer);
    const auto opted =
        measure_pdf("sample/borderless.pdf", 1, pages, TextMode::automatic, Borderless::enabled);
    EXPECT_FALSE(opted.at(0).kept);
    ASSERT_TRUE(pages.front().text_layer);
    EXPECT_EQ(pages.front().text_layer->page.quality(), WordQuality::potentially_usable);
    EXPECT_EQ(pages.front().ocr_calls, 0u);
}
} // namespace
