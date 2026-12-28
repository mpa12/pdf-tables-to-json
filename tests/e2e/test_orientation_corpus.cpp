#include "quality/orientation_fixture.h"
#include "debug/trace_pdf.h"
#include "pdf/render.h"
#include "quality/report.h"
#include "io/subprocess.h"
#include "ocr/border_cleanup.h"
#include "ocr/cell_recognition.h"
#include "ocr/orientation_samples.h"
#include "tables/table_rotation.h"
#include "pipeline/page_processing.h"
#include "pipeline/table_orientation.h"
#include "support/working_directory.h"
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>
#include <opencv2/imgproc.hpp>
#include <algorithm>
#include <array>
#include <fstream>
#include <set>
#include <sstream>

namespace {
using nlohmann::json;
using namespace parsing;
using process_pdf::detail::DocumentReader;

class OrientationCorpus : public testing::Test {
  protected:
    test_support::WorkingDirectory directory;
    void SetUp() override { quality::write_orientation_fixture("sample"); }
};

TEST_F(OrientationCorpus, LabelsPhysicalTablesAndUprightRaggedRowsBeforeExtraction) {
    EXPECT_THROW(quality::write_orientation_fixture("sample"), std::runtime_error);
    const auto labels = json::parse(std::ifstream("sample/labels.json"));
    const auto truth = json::parse(std::ifstream("sample/expected.json"));
    ASSERT_EQ(labels.size(), 22u);
    ASSERT_EQ(labels.size(), truth.size());
    const auto invoice = json::parse(R"([["Invoice Счёт"],["Москва\nРоссия","12.03.2024","15%"],
                                         ["-12,50",""],["London","1 234,56","0012"]])");
    std::set<std::pair<int, std::string>> identities;
    for (size_t i = 0; i < labels.size(); ++i) {
        SCOPED_TRACE(i);
        const auto& label = labels.at(i);
        const int page = label.at("sourcePage");
        EXPECT_EQ(page, static_cast<int>(std::min(i + 1, size_t{21})));
        EXPECT_TRUE(identities.emplace(page, label.at("id").get<std::string>()).second);
        EXPECT_EQ(truth.at(i).at("page"), page);
        const int input = label.at("contentCW").get<int>() + label.at("pageCW").get<int>();
        EXPECT_EQ(label.at("correctionCW"), (360 - input % 360) % 360);
        EXPECT_EQ(label.at("informative"), page < 16 || page > 19);
        const auto& rows = truth.at(i).at("table");
        if (label.at("id") == "invoice") {
            EXPECT_EQ(rows, invoice);
            EXPECT_EQ(label.at("cells").at(0).at("colspan"), 3);
            EXPECT_EQ(label.at("cells").at(1).at("rowspan"), 2);
        }
        if (page >= 12 && page <= 15) {
            EXPECT_EQ(rows, truth.at(11).at("table"));
        }
        if (page >= 16 && page <= 19) {
            EXPECT_EQ(rows, truth.at(15).at("table"));
        }
        size_t count = 0;
        for (const auto& row : rows) count += row.size();
        EXPECT_EQ(count, label.at("cells").size());
    }
    EXPECT_EQ(labels.at(19).at("cells").at(0).at("vertical"), true);
    EXPECT_EQ(labels.at(20).at("correctionCW"), 180);
    EXPECT_EQ(labels.at(21).at("correctionCW"), 270);
    EXPECT_NE(labels.at(20).at("center"), labels.at(21).at("center"));
}

TEST_F(OrientationCorpus, RendersClockwiseContentSkewAndRealMetadataWithoutClipping) {
    const auto labels = json::parse(std::ifstream("sample/labels.json"));
    const int turns[]{0, 90, 180, 270, 90, 180, 270, 90, 180, 270, 0};
    const int skew[]{0, 0, 0, 0, 2, -2, 2, 0, 0, 0, 0};
    for (bool scan : {false, true}) {
        SCOPED_TRACE(scan);
        DocumentReader doc(scan ? "sample/scan.pdf" : "sample/native.pdf");
        ASSERT_EQ(doc.page_count(), 21);
        const auto upright = doc.grayscale(0);
        ASSERT_EQ(upright.rows, upright.cols);
        const float mid = (upright.rows - 1) / 2.0f;
        for (int i = 0; i < doc.page_count(); ++i) {
            SCOPED_TRACE(i + 1);
            bool unchanged = false;
            const auto render = doc.grayscale(i, &unchanged);
            EXPECT_EQ(unchanged, i < 7 || i > 10);
            EXPECT_EQ(doc.words(i).empty(), scan);
            const cv::Mat ink = render < 128;
            ASSERT_GT(cv::countNonZero(ink), 0);
            const auto bounds = cv::boundingRect(ink);
            EXPECT_GT(bounds.x, 10);
            EXPECT_GT(bounds.y, 10);
            EXPECT_LT(bounds.br().x, render.cols - 10);
            EXPECT_LT(bounds.br().y, render.rows - 10);
            if (i == 20) {
                // The heading is separate from the wide upper and tall lower grids.
                EXPECT_GT(cv::countNonZero(ink.rowRange(0, 200)), 0);
                const auto upper = cv::boundingRect(ink.rowRange(200, 950));
                const auto lower = cv::boundingRect(ink.rowRange(950, ink.rows));
                EXPECT_GT(upper.width, 2 * upper.height);
                EXPECT_GT(lower.height, 2 * lower.width);
            }
            if (i >= 11) continue;
            EXPECT_EQ(labels.at(i).at("correctionCW"), (360 - turns[i]) % 360);
            EXPECT_EQ(labels.at(i).at("skewCW"), skew[i]);
            // OpenCV positive angles are counterclockwise. Compare ink rather than white area.
            cv::Mat expected;
            const auto matrix = cv::getRotationMatrix2D({mid, mid}, -turns[i] - skew[i], 1);
            cv::warpAffine(upright < 128, expected, matrix, upright.size(), cv::INTER_NEAREST);
            const auto kernel = cv::getStructuringElement(cv::MORPH_RECT, {5, 5});
            cv::Mat expanded;
            cv::dilate(expected, expanded, kernel);
            EXPECT_LT(cv::countNonZero(ink & ~expanded), 0.01 * cv::countNonZero(ink));
            cv::dilate(ink, expanded, kernel);
            EXPECT_LT(cv::countNonZero(expected & ~expanded), 0.01 * cv::countNonZero(expected));
        }
    }
}

void check_invoice_scan(const tables_to_json::TableFrame& frame, const json& cells) {
    using namespace tables_to_json;
    ASSERT_EQ(frame.cells.size(), cells.size());
    // The fixture uses 120 x 60 point slots. Match every physical interior,
    // not just the row count or a round trip through the helper.
    constexpr int width = 120, height = 60;
    for (const auto& expected : cells) {
        SCOPED_TRACE(expected.dump());
        const size_t col = expected.at("column"), row = expected.at("row");
        const auto cell =
            std::find_if(frame.cells.begin(), frame.cells.end(), [&](const GridCell& c) {
                return c.range && c.range->row == row && c.range->column == col;
            });
        ASSERT_NE(cell, frame.cells.end());
        EXPECT_EQ(cell->range->rowspan, expected.at("rowspan"));
        EXPECT_EQ(cell->range->colspan, expected.at("colspan"));
        EXPECT_NEAR(cell->interior.x * frame.scale, col * width, grid_tolerance);
        EXPECT_NEAR(cell->interior.y * frame.scale, row * height, grid_tolerance);
        EXPECT_NEAR(cell->interior.width * frame.scale, cell->range->colspan * width,
                    grid_tolerance);
        EXPECT_NEAR(cell->interior.height * frame.scale, cell->range->rowspan * height,
                    grid_tolerance);
        EXPECT_TRUE(cell->words.empty());
    }
}

TEST_F(OrientationCorpus, ForcedTurnsRestoreNativeJsonAndScanCellGeometryWithoutOcr) {
    using namespace tables_to_json;
    const auto truth = json::parse(std::ifstream("sample/expected.json"));
    const auto labels = json::parse(std::ifstream("sample/labels.json"));
    json actual = json::array();
    for (bool scan : {false, true}) {
        SCOPED_TRACE(scan);
        DocumentReader doc(scan ? "sample/scan.pdf" : "sample/native.pdf");
        // Four scan invoices exercise all turns. Check the entire native corpus,
        // including small skew, /Rotate, cancellation and the mixed final page.
        const int pages = scan ? 4 : doc.page_count();
        for (int i = 0; i < pages; ++i) {
            SCOPED_TRACE(i + 1);
            auto gray = doc.grayscale(i);
            auto selection = process_pdf::detail::select_grid(gray);
            ASSERT_TRUE(selection.kept);
            ExtractionStats stats;
            process_pdf::detail::attach_pdf_words(selection, doc.words(i), stats);
            gray = selection.aligned_source(gray);
            auto& grid = selection.grid;
            std::vector<cv::Rect> interiors;
            for (const auto& group : grid)
                for (const auto& cell : group) interiors.push_back(cell.interior);
            const auto erase = text_layer_pdf::border_erase_mask(gray, selection.mask, interiors,
                                                                 pdf::default_dpi);
            gray.setTo(255, erase);
            selection.binary.setTo(255, erase);
            std::vector<TableFrame> frames;
            for (size_t g = 0; g < grid.size(); ++g) {
                if (grid[g].empty()) continue;
                cv::Rect2d bounds;
                for (const auto& cell : grid[g]) bounds |= cell.bounds;
                const auto label =
                    std::find_if(labels.begin(), labels.end(), [&](const json& entry) {
                        const auto& center = entry.at("center");
                        return entry.at("sourcePage") == i + 1 &&
                               bounds.contains({center[0], center[1]});
                    });
                ASSERT_NE(label, labels.end());
                const auto turn =
                    static_cast<image::QuarterTurn>(label->at("correctionCW").get<int>());
                frames.push_back(rotate_table(grid, g, selection.binary, gray, turn));
                if (scan) {
                    check_invoice_scan(frames.back(), label->at("cells"));
                    // Select on the uncorrected scan. Use the upright frame only to
                    // identify the eight filled interiors independently of their order.
                    const auto samples = text_layer_pdf::orientation_samples(
                        grid[g], selection.binary, gray, pdf::default_dpi);
                    std::set<std::pair<size_t, size_t>> selected;
                    for (const auto& sample : samples) {
                        EXPECT_EQ(sample.crop, grid[g].at(sample.cell).interior);
                        const auto& range = frames.back().cells.at(sample.cell).range;
                        ASSERT_TRUE(range);
                        EXPECT_TRUE(selected.emplace(range->row, range->column).second);
                    }
                    EXPECT_EQ(selected.size(), 8u);
                    EXPECT_EQ(selected.count({2, 2}), 0u);
                }
            }
            ASSERT_EQ(frames.size(), i == 20 ? 2u : 1u);
            if (scan) continue;
            for (const auto& table : export_with_frames(grid, frames)) {
                std::ostringstream result;
                write_table(result, i + 1, table);
                actual.push_back(json::parse(result.str()));
            }
        }
    }
    EXPECT_EQ(actual, truth);
}

TEST_F(OrientationCorpus, DecidesEachGroupBeforeAnyTableRotation) {
    using namespace process_pdf::detail;
    const auto labels = json::parse(std::ifstream("sample/labels.json"));
    for (bool scan : {false, true}) {
        SCOPED_TRACE(scan);
        DocumentReader doc(scan ? "sample/scan.pdf" : "sample/native.pdf");
        text_layer_pdf::WorkerOcr worker;
        OrientationTrace trace;
        // Both directions on the same page, a vertical header and a sparse control.
        for (int page : {21, 20, 17}) {
            SCOPED_TRACE(page);
            auto gray = doc.grayscale(page - 1);
            auto selection = select_grid(gray);
            ASSERT_TRUE(selection.kept);
            tables_to_json::ExtractionStats stats;
            attach_pdf_words(selection, doc.words(page - 1), stats);
            gray = selection.aligned_source(gray);
            erase_borders(selection, gray, nullptr, nullptr);
            std::set<std::string> seen;
            for (const auto& group : selection.grid) {
                if (group.empty()) continue;
                const auto result = table_orientation(group, gray, selection.binary,
                                                      selection.adaptive, worker, &trace);
                SCOPED_TRACE(result.reason);
                cv::Rect2d bounds;
                for (const auto& cell : group) bounds |= cell.bounds;
                const auto label =
                    std::find_if(labels.begin(), labels.end(), [&](const json& entry) {
                        const auto& center = entry.at("center");
                        return entry.at("sourcePage") == page &&
                               bounds.contains({center[0], center[1]});
                    });
                ASSERT_NE(label, labels.end());
                ASSERT_TRUE(seen.insert(label->at("id").get<std::string>()).second);
                const bool informative = label->at("informative");
                if (informative) {
                    ASSERT_TRUE(result.correction);
                    EXPECT_EQ(static_cast<int>(*result.correction), label->at("correctionCW"));
                } else {
                    EXPECT_FALSE(result.correction);
                    EXPECT_EQ(result.reason, "noReliableVotes");
                    EXPECT_EQ(result.reliable_votes, 0u);
                }
                if (!scan && informative) {
                    EXPECT_EQ(result.method, OrientationMethod::native);
                    EXPECT_EQ(result.reason, "nativeConsensus");
                    EXPECT_EQ(result.probe_calls, 0u);
                    EXPECT_FALSE(worker.initialized());
                    EXPECT_TRUE(trace.probes.empty());
                    EXPECT_EQ(trace.native.size(), result.samples);
                    if (page == 20) {
                        EXPECT_EQ(result.votes[1], 1u);
                        EXPECT_DOUBLE_EQ(result.agreement, 8.0 / 9);
                    }
                } else {
                    EXPECT_EQ(result.method, OrientationMethod::ocr);
                    EXPECT_EQ(trace.native_reason, scan ? "noNativeWords" : "insufficientSupport");
                    EXPECT_EQ(trace.native.size(), scan ? 0u : 4u);
                    EXPECT_EQ(trace.probes.size(), result.samples);
                    EXPECT_GT(result.probe_calls, 0u);
                    EXPECT_TRUE(worker.initialized());
                }
                std::array<size_t, 4> votes{};
                size_t calls = 0;
                std::set<size_t> cells;
                if (result.method == OrientationMethod::native) {
                    for (const auto& sample : trace.native) {
                        EXPECT_TRUE(cells.insert(sample.cell).second);
                        if (sample.correction)
                            ++votes.at(static_cast<size_t>(*sample.correction) / 90);
                    }
                }
                for (const auto& entry : trace.probes) {
                    EXPECT_TRUE(cells.insert(entry.sample.cell).second);
                    EXPECT_EQ(entry.sample.crop, group.at(entry.sample.cell).interior);
                    const auto& probe = entry.probe;
                    for (const auto& score : probe.scores) calls += score.has_value();
                    if (probe.correction) ++votes.at(static_cast<size_t>(*probe.correction) / 90);
                }
                EXPECT_EQ(calls, result.probe_calls);
                EXPECT_EQ(votes, result.votes);
            }
            EXPECT_EQ(seen.size(), page == 21 ? 2u : 1u);
        }
    }
}

std::string serialized(const process_pdf::ProcessingResult& pages) {
    std::ostringstream out;
    process_pdf::write_result(out, pages);
    return out.str();
}

TEST_F(OrientationCorpus, RestoresUprightRowsThroughTheAutomaticPipeline) {
    using namespace process_pdf::detail;
    const auto truth = json::parse(std::ifstream("sample/expected.json"));
    const auto labels = json::parse(std::ifstream("sample/labels.json"));
    std::vector<process_pdf::PageMetrics> metrics;
    const auto pages = process_pdf::measure_pdf("sample/native.pdf", 3, metrics);
    const auto actual = json::parse(serialized(pages));
    ASSERT_EQ(actual.size(), truth.size());
    ASSERT_EQ(metrics.size(), 21u);
    DocumentReader doc("sample/native.pdf");
    text_layer_pdf::WorkerOcr worker;
    for (size_t i = 0; i < labels.size(); ++i) {
        const auto& label = labels.at(i);
        const int index = label.at("sourcePage").get<int>() - 1;
        SCOPED_TRACE(index + 1);
        const auto& page = metrics.at(index);
        EXPECT_EQ(page.probe_calls, 0u);
        EXPECT_EQ(page.ocr_calls, 0u);
        ASSERT_EQ(page.orientations.size(), pages.at(index).tables.size());
        const auto& center = label.at("center");
        const auto record = std::find_if(page.orientations.begin(), page.orientations.end(),
                                         [&](const auto& entry) {
                                             return entry.bounds.contains({center[0], center[1]});
                                         });
        ASSERT_NE(record, page.orientations.end());
        const auto& decision = record->decision;
        if (label.at("informative")) {
            EXPECT_EQ(decision.method, OrientationMethod::native);
            ASSERT_TRUE(decision.correction);
            EXPECT_EQ(static_cast<int>(*decision.correction), label.at("correctionCW"));
            EXPECT_EQ(actual.at(i), truth.at(i));
        } else {
            // Without support, preserve physical order instead of guessing upright.
            EXPECT_FALSE(decision.correction);
            const auto physical =
                process_page(doc, index, worker, nullptr, nullptr, process_pdf::TextMode::native);
            EXPECT_EQ(pages.at(index).tables, physical.tables);
        }
    }
    const auto report = quality::make_report(pages, metrics, 3, 0, &labels);
    EXPECT_EQ(report.at("nativeDecisions"), 18);
    const auto& score = report.at("orientationQuality");
    EXPECT_EQ(score.at("informative").at("correct"), 18);
    EXPECT_EQ(score.at("ambiguous").at("undetermined"), 4);
    EXPECT_EQ(score.at("falseRotationRate"), 0);
    EXPECT_EQ(score.at("correctionRate"), 1);
    EXPECT_EQ(score.at("missingTables"), 0);
    EXPECT_EQ(score.at("extraTables"), 0);
    EXPECT_GT(pages.back().stats.omitted_words, 0u);
    EXPECT_FALSE(std::filesystem::exists("output"));
}

TEST_F(OrientationCorpus, ReadsTurnedScansWithoutUsingProbeTextOrChangingSparseGrids) {
    const auto labels = json::parse(std::ifstream("sample/labels.json"));
    const auto truth = json::parse(std::ifstream("sample/expected.json"));
    struct Capture final : debug::PageObserver {
        void grid_selected(int, const cv::Mat&, const debug::GridTrace&,
                           const process_pdf::detail::GridSelection&) override {}
        void borders_ready(const cv::Mat&, const cv::Mat&) override {}
        void orientation_decided(const process_pdf::OrientationMetrics& record,
                                 const process_pdf::detail::OrientationTrace& trace,
                                 const std::vector<tables_to_json::GridCell>& group) override {
            ++tables;
            EXPECT_TRUE(trace.native.empty());
            EXPECT_EQ(trace.probes.size(), record.decision.samples);
            for (const auto& entry : trace.probes) {
                EXPECT_EQ(entry.sample.crop, group.at(entry.sample.cell).interior);
                calls += entry.probe.calls;
            }
        }
        void cells_read(const cv::Mat&, const tables_to_json::Grid& grid,
                        const debug::CellTraces& cells) override {
            for (const auto& group : grid) {
                for (const auto& cell : group) {
                    const auto& trace = cells.at(&cell);
                    if (!trace.chosen) continue;
                    EXPECT_EQ(cell.ocr_bounds, trace.attempts.at(*trace.chosen).crop);
                    EXPECT_EQ(cell.ocr_bounds & cell.interior, cell.ocr_bounds);
                    for (const auto& word : cell.words)
                        EXPECT_TRUE(cell.bounds.contains({word.left, word.top}));
                }
            }
        }
        size_t tables = 0, calls = 0;
    };
    DocumentReader doc("sample/scan.pdf");
    text_layer_pdf::WorkerOcr worker;
    // All four turns, skew, metadata cancellation, numbers, a sparse control
    // and a vertical heading. The mixed page is checked with detailed debug.
    for (int page : {1, 2, 3, 4, 6, 11, 13, 17, 20}) {
        SCOPED_TRACE(page);
        process_pdf::PageMetrics metrics;
        Capture capture;
        const auto result =
            process_pdf::detail::process_page(doc, page - 1, worker, &metrics, &capture);
        EXPECT_EQ(capture.tables, 1u);
        EXPECT_EQ(capture.calls, metrics.probe_calls);
        ASSERT_TRUE(result.kept);
        ASSERT_EQ(result.tables.size(), 1u);
        ASSERT_EQ(metrics.orientations.size(), 1u);
        const auto& decision = metrics.orientations.front().decision;
        EXPECT_EQ(metrics.probe_calls, decision.probe_calls);
        EXPECT_EQ(metrics.ocr_calls - metrics.ocr_retries + metrics.skipped_empty,
                  metrics.detected_cells);
        const auto& label = labels.at(page - 1);
        const auto& table = result.tables.front();
        const auto& expected = truth.at(page - 1).at("table");
        if (!label.at("informative")) {
            EXPECT_FALSE(decision.correction);
            EXPECT_EQ(metrics.probe_calls, 0u);
            ASSERT_EQ(table.size(), 2u);
            EXPECT_EQ(table.at(0).size(), 2u);
            EXPECT_EQ(table.at(1).size(), 2u);
            continue;
        }
        ASSERT_TRUE(decision.correction);
        EXPECT_EQ(static_cast<int>(*decision.correction), label.at("correctionCW"));
        EXPECT_GT(metrics.probe_calls, 0u);
        if (label.at("id") == "headers") {
            // Individual vertical header recognition is not a table correction.
            ASSERT_EQ(table.size(), 3u);
            EXPECT_EQ(json(table.back()), expected.back());
        } else {
            EXPECT_EQ(json(table), expected);
        }
    }
}

TEST_F(OrientationCorpus, KeepsPhysicalIdentitiesAndExactDebugParityAcrossLocalFrames) {
    // Limit expensive tracing to one rotated, skewed invoice and the two-table page.
    ASSERT_EQ(io::run_process("qpdf",
                              {"--empty", "--pages", "sample/scan.pdf", "5,21", "--", "pair.pdf"},
                              io::ExecutableLookup::SearchPath, "start qpdf", "wait for qpdf"),
              0);
    const auto plain = serialized(process_pdf::process_pdf("pair.pdf", 1));
    std::vector<process_pdf::PageMetrics> pages;
    EXPECT_EQ(serialized(process_pdf::measure_pdf("pair.pdf", 2, pages)), plain);
    ASSERT_EQ(pages.size(), 2u);
    const auto& mixed = pages.back();
    ASSERT_EQ(mixed.orientations.size(), 2u);
    ASSERT_EQ(mixed.coverage.size(), 2u);
    size_t probes = 0;
    for (size_t g = 0; g < 2; ++g) {
        const auto& record = mixed.orientations[g];
        EXPECT_EQ(record.group, mixed.coverage[g].group);
        EXPECT_GT(record.decision.probe_calls, 0u);
        probes += record.decision.probe_calls;
        EXPECT_EQ(record.decision.correction, record.bounds.y < 200
                                                  ? image::QuarterTurn::half
                                                  : image::QuarterTurn::counterclockwise);
    }
    EXPECT_EQ(mixed.probe_calls, probes);
    EXPECT_EQ(mixed.detected_cells, 18u);
    EXPECT_EQ(mixed.accepted_ocr_cells, 18u);
    EXPECT_EQ(mixed.ocr_calls - mixed.ocr_retries, 18u);
    EXPECT_EQ(mixed.skipped_empty, 0u);
    EXPECT_FALSE(std::filesystem::exists("output"));
    EXPECT_EQ(serialized(debug::trace_pdf("pair.pdf")), plain);
    std::ifstream published("output/debug/pair/20_result.json");
    ASSERT_TRUE(published);
    std::ostringstream bytes;
    bytes << published.rdbuf();
    EXPECT_EQ(bytes.str(), plain);
    const auto actual = json::parse(plain);
    const auto truth = json::parse(std::ifstream("sample/expected.json"));
    ASSERT_EQ(actual.size(), 3u);
    EXPECT_EQ(actual.at(0).at("table"), truth.at(4).at("table"));
    EXPECT_EQ(actual.at(1).at("table").front(), truth.at(20).at("table").front());
    EXPECT_EQ(actual.at(2).at("table"), truth.at(21).at("table"));
    const auto report = json::parse(std::ifstream("output/debug/pair/report.json"));
    const auto& tables = report.at("pages").at(1).at("tables");
    ASSERT_EQ(tables.size(), 2u);
    size_t calls = 0;
    const auto rect = [](const json& box) {
        return cv::Rect2d(box.at("x"), box.at("y"), box.at("width"), box.at("height"));
    };
    for (size_t t = 0; t < tables.size(); ++t) {
        const auto& cells = tables.at(t).at("cells");
        ASSERT_EQ(cells.size(), 9u);
        const auto& decision = tables.at(t).at("orientation");
        EXPECT_EQ(decision.at("status"), "corrected");
        EXPECT_EQ(decision.at("method"), "ocr");
        EXPECT_EQ(decision.at("correctionCW"), t ? 270 : 180);
        EXPECT_EQ(decision.at("nativeSamples"), json::array());
        EXPECT_EQ(decision.at("probes").size(), decision.at("samples"));
        EXPECT_EQ(decision.at("votes").at(t ? 3 : 2), decision.at("reliableVotes"));
        size_t probe_calls = 0;
        for (const auto& probe : decision.at("probes")) {
            const auto& cell = cells.at(probe.at("cellIndex").get<size_t>());
            EXPECT_EQ(probe.at("cellId"), cell.at("id"));
            EXPECT_FALSE(probe.at("axis").empty());
            ASSERT_EQ(probe.at("scores").size(), 4u);
            for (const auto& score : probe.at("scores")) probe_calls += score.is_number();
        }
        EXPECT_EQ(decision.at("probeCalls"), probe_calls);
        EXPECT_GT(probe_calls, 0u);
        for (const auto& cell : cells) {
            const size_t r = cell.at("row").get<size_t>() - 1,
                         c = cell.at("column").get<size_t>() - 1;
            const auto pos = t == 0 ? json::array({2 - r, 2 - c}) : json::array({2 - c, r});
            EXPECT_EQ(cell.at("exportPosition"), pos);
            EXPECT_EQ(
                cell.at("finalText"),
                actual.at(t + 1).at("table").at(pos[0].get<size_t>()).at(pos[1].get<size_t>()));
            const auto box = rect(cell.at("bounds"));
            for (const auto& attempt : cell.at("attempts")) {
                ++calls;
                const auto crop = rect(attempt.at("crop"));
                EXPECT_EQ(crop & box, crop);
                for (const auto& word : attempt.at("words")) {
                    const auto ink = rect(word.at("bounds"));
                    EXPECT_EQ(ink & box, ink);
                }
            }
        }
    }
    EXPECT_EQ(calls, mixed.ocr_calls);
}

TEST_F(OrientationCorpus, ShowsNativeDissentWithoutInventingProbesOrAnUprightDecision) {
    ASSERT_EQ(io::run_process(
                  "qpdf", {"--empty", "--pages", "sample/native.pdf", "20,17", "--", "votes.pdf"},
                  io::ExecutableLookup::SearchPath, "start qpdf", "wait for qpdf"),
              0);
    const auto plain = serialized(process_pdf::process_pdf("votes.pdf", 1));
    EXPECT_EQ(serialized(debug::trace_pdf("votes.pdf")), plain);
    const auto report = json::parse(std::ifstream("output/debug/votes/report.json"));
    const auto& pages = report.at("pages");
    const auto& table = pages.at(0).at("tables").at(0);
    const auto& header = table.at("orientation");
    EXPECT_EQ(header.at("status"), "upright");
    EXPECT_EQ(header.at("method"), "native");
    EXPECT_EQ(header.at("correctionCW"), 0);
    EXPECT_EQ(header.at("votes"), json::array({8, 1, 0, 0}));
    EXPECT_EQ(header.at("nativeSamples").size(), 9u);
    EXPECT_EQ(header.at("probes"), json::array());
    EXPECT_EQ(report.at("probeCalls"), 0);
    const auto& sparse = pages.at(1).at("tables").at(0).at("orientation");
    EXPECT_EQ(sparse.at("correctionCW"), nullptr);
    EXPECT_EQ(sparse.at("status"), "undetermined");
    EXPECT_EQ(sparse.at("reason"), "insufficientCells");
    const auto doc = pdf::open_document("output/debug/votes/15_ocr_regions.pdf");
    const auto page = pdf::load_page(*doc, 0);
    const auto bytes = page->text().to_utf8();
    const std::string text(bytes.begin(), bytes.end());
    EXPECT_NE(text.find("dissent 90"), std::string::npos);
    EXPECT_NE(text.find("support 0"), std::string::npos);
    const pdf::Renderer renderer;
    auto rendered = renderer.render(*page, 72, "Cannot render orientation votes");
    const auto pixels = pdf::pixel_view(rendered);
    cv::Mat red;
    cv::inRange(pixels(cv::Rect(42, 90, 112, 80)), cv::Scalar(0, 0, 170), cv::Scalar(140, 140, 255),
                red);
    EXPECT_GT(cv::countNonZero(red), 50);
}

TEST_F(OrientationCorpus, ReadsUprightNativeAndImageOnlyControls) {
    const auto truth = json::parse(std::ifstream("sample/expected.json"));
    for (bool scan : {false, true}) {
        SCOPED_TRACE(scan);
        DocumentReader doc(scan ? "sample/scan.pdf" : "sample/native.pdf");
        text_layer_pdf::WorkerOcr worker;
        for (int i : {0, 11}) {
            SCOPED_TRACE(i + 1);
            process_pdf::PageMetrics metrics;
            const auto page = process_pdf::detail::process_page(doc, i, worker, &metrics);
            ASSERT_TRUE(page.kept);
            ASSERT_EQ(page.tables.size(), 1u);
            EXPECT_EQ(json(page.tables.front()), truth.at(i).at("table"));
            EXPECT_EQ(metrics.native_cells,
                      scan ? 0u : metrics.detected_cells - metrics.skipped_empty);
            EXPECT_EQ(metrics.ocr_calls > 0, scan);
        }
    }
}
} // namespace
