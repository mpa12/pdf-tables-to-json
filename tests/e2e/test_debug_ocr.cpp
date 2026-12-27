#include "debug/ocr_pdf.h"
#include "debug/trace_pdf.h"
#include "debug/table_order.h"
#include "ocr/cell_recognition.h"
#include "pdf/render.h"
#include "pipeline/page_processing.h"
#include "support/working_directory.h"
#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <fstream>
#include <map>
#include <nlohmann/json.hpp>
#include <sstream>
#include <opencv2/imgproc.hpp>

namespace {
using namespace parsing;
using testing::HasSubstr;
namespace fs = std::filesystem;

void make_document() {
    pdf::Surface surface(cairo_pdf_surface_create("read.pdf", 360, 240), cairo_surface_destroy);
    pdf::Context context(cairo_create(surface.get()), cairo_destroy);
    auto* cr = context.get();
    cairo_show_page(cr);
    cairo_set_line_width(cr, 1);
    cairo_select_font_face(cr, "DejaVu Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(cr, 17);
    for (bool mixed : {false, true}) {
        cairo_rectangle(cr, 20, 20, 320, 200);
        cairo_move_to(cr, 180, 20);
        cairo_line_to(cr, 180, 220);
        cairo_move_to(cr, 20, 120);
        cairo_line_to(cr, 340, 120);
        cairo_stroke(cr);
        cairo_move_to(cr, 43, 62);
        cairo_show_text(cr, "Итого:");
        cairo_move_to(cr, 43, 86);
        cairo_show_text(cr, "001,2");
        if (mixed) {
            cairo_move_to(cr, 215, 175);
            cairo_text_path(cr, "12345");
            cairo_fill(cr);
            // Native text only covers part of the ink in this cell.
            cairo_move_to(cr, 209, 70);
            cairo_show_text(cr, "12");
            // Continue at the current pen position with an explicit thousands separator.
            cairo_text_path(cr, " 345");
            cairo_fill(cr);
        }
        cairo_show_page(cr);
    }
    cairo_surface_finish(surface.get());
    pdf::check_cairo(cairo_surface_status(surface.get()));
}

class Capture final : public debug::PageObserver {
  public:
    void grid_selected(int, const cv::Mat&, const debug::GridTrace&,
                       const process_pdf::detail::GridSelection&) override {}
    void borders_ready(const cv::Mat&, const cv::Mat&) override {}
    void cells_read(const cv::Mat&, const tables_to_json::Grid& grid,
                    const debug::CellTraces& cells) override {
        for (const auto& table : debug::ordered_tables(grid))
            for (size_t i = 0; i < table.cells.size(); ++i)
                readings[debug::cell_id(table, i)] = cells.at(table.cells[i]);
    }
    std::map<std::string, debug::CellTrace> readings;
};

TEST(DebugOcr, RecordsRealSourcesAndAttemptsWithoutStartingOcrForNativeCells) {
    test_support::WorkingDirectory directory;
    make_document();
    process_pdf::detail::DocumentReader reader("read.pdf");
    text_layer_pdf::WorkerOcr worker;
    Capture capture;
    const auto native = process_pdf::detail::process_page(reader, 1, worker, nullptr, &capture);
    ASSERT_TRUE(native.kept);
    EXPECT_FALSE(worker.initialized());
    ASSERT_EQ(capture.readings.size(), 4u);
    EXPECT_EQ(capture.readings.at("R1C1").native_text, "Итого:\n001,2");
    EXPECT_EQ(native.tables.at(0), (tables_to_json::Table{{"Итого:\n001,2", ""}, {"", ""}}));
    EXPECT_EQ(capture.readings.at("R1C1").outcome, debug::Outcome::native);
    for (auto id : {"R1C2", "R2C1", "R2C2"}) {
        EXPECT_EQ(capture.readings.at(id).outcome, debug::Outcome::confirmed_empty);
        EXPECT_TRUE(capture.readings.at(id).attempts.empty());
    }
    process_pdf::PageMetrics metrics;
    const auto mixed = process_pdf::detail::process_page(reader, 2, worker, &metrics, &capture);
    ASSERT_TRUE(mixed.kept);
    EXPECT_TRUE(worker.initialized());
    const auto& partial = capture.readings.at("R1C2");
    const auto& outline = capture.readings.at("R2C2");
    EXPECT_EQ(mixed.tables.at(0),
              (tables_to_json::Table{{"Итого:\n001,2", "12 345"}, {"", "12345"}}));
    EXPECT_EQ(capture.readings.at("R1C1").outcome, debug::Outcome::native);
    EXPECT_EQ(capture.readings.at("R2C1").outcome, debug::Outcome::confirmed_empty);
    EXPECT_TRUE(capture.readings.at("R1C1").attempts.empty());
    EXPECT_TRUE(capture.readings.at("R2C1").attempts.empty());
    EXPECT_EQ(partial.native_text, "12");
    EXPECT_TRUE(partial.native_rejected);
    EXPECT_EQ(partial.native_rejection_reason, "uncoveredInk");
    EXPECT_EQ(partial.outcome, debug::Outcome::accepted);
    ASSERT_FALSE(partial.attempts.empty());
    EXPECT_FALSE(outline.native_rejected);
    EXPECT_EQ(metrics.ocr_calls - metrics.ocr_retries, 2u);
    EXPECT_EQ(metrics.ocr_calls, partial.attempts.size() + outline.attempts.size());
    ASSERT_TRUE(outline.chosen);
    ASSERT_LT(*outline.chosen, outline.attempts.size());
    EXPECT_EQ(outline.outcome, debug::Outcome::accepted);
    const auto& first = outline.attempts.front();
    EXPECT_EQ(first.preparation, text_layer_pdf::Preparation::Cleaned);
    EXPECT_EQ(first.reason, debug::RetryReason::none);
    EXPECT_TRUE(first.crop.contains({960, 710}));
    EXPECT_FALSE(first.crop.contains({800, 540}));
    ASSERT_FALSE(first.words.empty());
    EXPECT_TRUE(first.crop.contains(first.words.front().box.tl()));
    EXPECT_TRUE(first.confidence());
}

void draw_hidden_word(const char* hidden, bool outlined_digits) {
    pdf::Surface surface(cairo_pdf_surface_create("hidden.pdf", 360, 160), cairo_surface_destroy);
    pdf::Context context(cairo_create(surface.get()), cairo_destroy);
    auto* cr = context.get();
    cairo_set_line_width(cr, 1);
    cairo_rectangle(cr, 20, 30, 320, 100);
    cairo_move_to(cr, 180, 30);
    cairo_line_to(cr, 180, 130);
    cairo_stroke(cr);
    cairo_select_font_face(cr, "DejaVu Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(cr, 22);
    cairo_move_to(cr, 186, 88);
    cairo_show_text(cr, "0012");
    cairo_set_source_rgb(cr, 1, 1, 1);
    cairo_set_font_size(cr, 9);
    cairo_move_to(cr, 50, 80);
    cairo_show_text(cr, hidden);
    cairo_set_source_rgb(cr, 0, 0, 0);
    cairo_set_font_size(cr, 22);
    cairo_move_to(cr, 44, 88);
    if (outlined_digits) {
        cairo_text_path(cr, "12345");
        cairo_fill(cr);
    } else {
        cairo_show_text(cr, "12345");
    }
    cairo_show_page(cr);
    cairo_surface_finish(surface.get());
    pdf::check_cairo(cairo_surface_status(surface.get()));
}

TEST(DebugOcr, ReplacesOverlappingWordsOnlyInTheirOwnCell) {
    test_support::WorkingDirectory directory;
    // The white X is selectable but hidden under the visible number. Its small
    // box contains digit ink and covers less than half the larger word box.
    draw_hidden_word("X", false);
    process_pdf::detail::DocumentReader reader("hidden.pdf");
    text_layer_pdf::WorkerOcr worker;
    const auto native = process_pdf::detail::process_page(reader, 0, worker, nullptr, nullptr,
                                                          process_pdf::TextMode::native);
    EXPECT_FALSE(worker.initialized());
    EXPECT_EQ(native.tables.at(0), (tables_to_json::Table{{"12345 X", "0012"}}));
    Capture capture;
    process_pdf::PageMetrics metrics;
    const auto result = process_pdf::detail::process_page(reader, 0, worker, &metrics, &capture);
    EXPECT_EQ(result.tables.at(0), (tables_to_json::Table{{"12345", "0012"}}));
    EXPECT_EQ(metrics.native_cells, 1u);
    EXPECT_EQ(metrics.ocr_calls - metrics.ocr_retries, 1u);
    const auto& replaced = capture.readings.at("R1C1");
    EXPECT_EQ(replaced.native_rejection_reason, "overlappingWords");
    EXPECT_EQ(replaced.outcome, debug::Outcome::accepted);
    EXPECT_EQ(replaced.attempts.size(), metrics.ocr_calls);
    EXPECT_EQ(capture.readings.at("R1C2").outcome, debug::Outcome::native);
    EXPECT_TRUE(capture.readings.at("R1C2").attempts.empty());
}

TEST(DebugOcr, ReadsVisibleDigitsInsteadOfTheReplacementCharacterOnlyInAutomaticMode) {
    test_support::WorkingDirectory directory;
    // The only mapped word in the first cell is U+FFFD. The digits are paths.
    draw_hidden_word("\xef\xbf\xbd", true);
    process_pdf::detail::DocumentReader reader("hidden.pdf");
    text_layer_pdf::WorkerOcr worker;
    process_pdf::PageMetrics native, automatic;
    const auto mapped = process_pdf::detail::process_page(reader, 0, worker, &native, nullptr,
                                                          process_pdf::TextMode::native);
    EXPECT_EQ(mapped.tables.at(0), (tables_to_json::Table{{"\xef\xbf\xbd", "0012"}}));
    EXPECT_EQ(native.replacement_cells, 1u);
    EXPECT_EQ(native.ocr_calls, 0u);
    EXPECT_FALSE(worker.initialized());

    Capture capture;
    const auto visible = process_pdf::detail::process_page(reader, 0, worker, &automatic, &capture);
    EXPECT_EQ(visible.tables.at(0), (tables_to_json::Table{{"12345", "0012"}}));
    EXPECT_EQ(automatic.ocr_calls - automatic.ocr_retries, 1u);
    EXPECT_EQ(automatic.native_cells, 1u);
    const auto& replaced = capture.readings.at("R1C1");
    EXPECT_EQ(replaced.native_rejection_reason, "replacementCharacter");
    EXPECT_EQ(replaced.outcome, debug::Outcome::accepted);
    EXPECT_TRUE(capture.readings.at("R1C2").attempts.empty());
}

TEST(DebugOcr, RetryHistoryPreservesRejectedFirstCropAndUndoesZoomAndPaddingOnce) {
    using namespace text_layer_pdf;
    tesseract::TessBaseAPI engine;
    ASSERT_EQ(engine.Init(nullptr, "eng", tesseract::OEM_LSTM_ONLY), 0);
    engine.SetPageSegMode(tesseract::PSM_SPARSE_TEXT);
    // Same degraded first pass as the small-digit recovery fixture. The second
    // source forces real retries on a nonzero cell origin with small glyphs.
    cv::Mat gray(150, 360, CV_8U, cv::Scalar(255));
    const cv::Rect cell(80, 40, 220, 90);
    cv::putText(gray, "12345", {130, 90}, cv::FONT_HERSHEY_SIMPLEX, 0.65, 0, 1, cv::LINE_AA);
    const auto ink = cv::boundingRect(gray < 225);
    auto degraded = gray.clone();
    degraded(ink).setTo(0);
    CellStats stats;
    debug::CellTrace rejected, recovered;
    EXPECT_TRUE(recognize_cells(degraded, {}, {{cell, true, nullptr, nullptr, 0, &rejected}},
                                engine, dpi, stats)
                    .empty());
    ASSERT_EQ(rejected.attempts.size(), 1u);
    EXPECT_EQ(rejected.outcome, debug::Outcome::rejected);
    EXPECT_EQ(stats.calls, 1u);
    EXPECT_EQ(stats.accepted_cells, 0u);
    EXPECT_TRUE(rejected.attempts.front().below_confidence);
    cv::Rect crop;
    // The failed layout before this request must not shift the retry's destination.
    std::vector<tables_to_json::Word> blank, words;
    const auto unassigned =
        recognize_cells(degraded, gray,
                        {{{0, 0, 80, 40}, false, nullptr, nullptr, 0, nullptr, &blank},
                         {cell, true, &crop, nullptr, 0, &recovered, &words}},
                        engine, dpi, stats);
    EXPECT_TRUE(unassigned.empty());
    EXPECT_TRUE(blank.empty());
    ASSERT_EQ(words.size(), 1u);
    EXPECT_EQ(words.front().text, "12345");
    EXPECT_EQ(stats.recognized_pale_cells, 1u);
    EXPECT_EQ(stats.accepted_cells, 1u);
    ASSERT_EQ(recovered.attempts.size(), 3u);
    EXPECT_EQ(recovered.attempts.size(), stats.calls);
    EXPECT_EQ(recovered.attempts[0].crop, cell);
    EXPECT_EQ(recovered.attempts[0].text, rejected.attempts[0].text);
    EXPECT_EQ(recovered.attempts[1].preparation, Preparation::Gray);
    EXPECT_EQ(recovered.attempts[2].preparation, Preparation::Otsu);
    EXPECT_EQ(recovered.attempts[1].reason, debug::RetryReason::doubtful);
    ASSERT_TRUE(recovered.chosen);
    ASSERT_NE(*recovered.chosen, 0u);
    const auto& winner = recovered.attempts.at(*recovered.chosen);
    EXPECT_EQ(winner.crop, crop);
    EXPECT_NE(winner.crop, recovered.attempts.front().crop);
    EXPECT_EQ(winner.text, "12345");
    ASSERT_EQ(winner.words.size(), 1u);
    EXPECT_NEAR(winner.words[0].box.x, ink.x, 3);
    EXPECT_NEAR(winner.words[0].box.y, ink.y, 3);
    EXPECT_EQ(engine.GetPageSegMode(), tesseract::PSM_SPARSE_TEXT);
}

TEST(DebugOcr, RetriesOnlyCrossedTextInTheAlignedFrame) {
    test_support::WorkingDirectory directory;
    pdf::Surface surface(cairo_pdf_surface_create("band.pdf", 360, 240), cairo_surface_destroy);
    pdf::Context context(cairo_create(surface.get()), cairo_destroy);
    auto* cr = context.get();
    // The scanner stripe stays vertical while the paper and text are skewed.
    cairo_set_source_rgb(cr, 0.9, 0.9, 0.9);
    cairo_rectangle(cr, 71, 0, 2, 240);
    cairo_fill(cr);
    cairo_rotate(cr, 3 * CV_PI / 180);
    cairo_set_source_rgb(cr, 0, 0, 0);
    cairo_set_line_width(cr, 1);
    cairo_rectangle(cr, 24, 20, 300, 180);
    cairo_move_to(cr, 174, 20);
    cairo_line_to(cr, 174, 200);
    cairo_move_to(cr, 24, 110);
    cairo_line_to(cr, 324, 110);
    cairo_stroke(cr);
    cairo_select_font_face(cr, "DejaVu Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(cr, 16);
    for (int y : {58, 84}) {
        cairo_move_to(cr, 50, y);
        cairo_text_path(cr, "12345");
        cairo_fill(cr);
    }
    cairo_move_to(cr, 220, 70);
    cairo_text_path(cr, "12345");
    cairo_fill(cr);
    cairo_move_to(cr, 50, 165);
    cairo_show_text(cr, "12345");
    cairo_show_page(cr);
    cairo_surface_finish(surface.get());
    pdf::check_cairo(cairo_surface_status(surface.get()));

    std::vector<process_pdf::PageMetrics> ordinary, observed;
    const auto plain = process_pdf::measure_pdf("band.pdf", 1, ordinary);
    const auto traced = debug::trace_pdf("band.pdf", &observed);
    EXPECT_EQ(plain.at(0).tables, traced.at(0).tables);
    EXPECT_EQ(ordinary.at(0).ocr_calls, observed.at(0).ocr_calls);
    EXPECT_EQ(ordinary.at(0).ocr_calls, 4u);
    EXPECT_EQ(ordinary.at(0).ocr_retries, 2u);
    EXPECT_EQ(ordinary.at(0).retried_cells, 1u);
    const fs::path run = "output/debug/band";
    const auto report = nlohmann::json::parse(std::ifstream(run / "report.json"));
    const auto& page = report.at("pages").at(0);
    EXPECT_NE(page.at("rotationDegrees"), 0);
    ASSERT_EQ(page.at("scanArtifacts").size(), 1u);
    const auto& cells = page.at("tables").at(0).at("cells");
    ASSERT_EQ(cells.size(), 4u);
    EXPECT_EQ(cells[1].at("attempts").size(), 1u);
    EXPECT_EQ(cells[2].at("source"), "native");
    EXPECT_TRUE(cells[2].at("attempts").empty());
    EXPECT_TRUE(cells[3].at("attempts").empty());
    const auto& header = cells[0];
    EXPECT_EQ(header.at("id"), "R1C1");
    EXPECT_EQ(header.at("exportPosition"), nlohmann::json::array({0, 0}));
    EXPECT_EQ(header.at("finalText"), "12345\n12345");
    const auto& attempts = header.at("attempts");
    ASSERT_EQ(attempts.size(), 3u);
    EXPECT_EQ(attempts[1].at("preparation"), "gray");
    EXPECT_EQ(attempts[2].at("preparation"), "corrected");
    EXPECT_EQ(attempts[1].at("crop"), attempts[2].at("crop"));
    for (const auto& attempt : attempts) {
        EXPECT_EQ(attempt.at("mode"), "block");
        EXPECT_EQ(attempt.at("rawText"), "12345 12345");
        ASSERT_EQ(attempt.at("words").size(), 2u);
        for (size_t i = 0; i < 2; ++i) {
            const auto& bounds = attempt.at("words")[i].at("bounds");
            EXPECT_NEAR(bounds.at("x").get<double>(), 215, 8);
            EXPECT_NEAR(bounds.at("y").get<double>(), 267 + 108 * i, 9);
        }
    }
    for (const auto index : {1, 2}) {
        const auto& symbols = attempts[index].at("words")[0].at("symbolBounds");
        ASSERT_EQ(symbols.size(), 5u);
        EXPECT_NEAR(symbols[0].at("x").get<double>(), 215, 8);
        EXPECT_GT(attempts[index].at("inkCoverage").get<double>(), 0.9);
    }
    EXPECT_EQ(attempts[1].at("retryReason"), "artifact");
    EXPECT_EQ(attempts[2].at("retryReason"), "artifact");
    EXPECT_EQ(header.at("chosenAttempt"), 0);
    EXPECT_EQ(header.at("artifact").at("decision"), "confirmed");
    ASSERT_FALSE(header.at("artifact").at("evidence").empty());
    EXPECT_EQ(cells[1].at("artifact"), nullptr);
    EXPECT_EQ(cells[2].at("artifact"), nullptr);
    EXPECT_EQ(ordinary[0].changed_retry_cells, 0u);
    const auto doc = pdf::open_document(run / "15a_artifact_ocr_regions.pdf");
    const auto view = pdf::load_page(*doc, 0);
    EXPECT_GT(view->page_rect().width(), 360);
    const auto bytes = view->text().to_utf8();
    EXPECT_THAT(std::string(bytes.begin(), bytes.end()), HasSubstr("T1 R1C1"));
}

TEST(DebugOcr, NativeTraceKeepsPartialWordsAndMarksOcrStagesSkipped) {
    test_support::WorkingDirectory directory;
    make_document();
    std::vector<process_pdf::PageMetrics> pages;
    const auto result = debug::trace_pdf("read.pdf", &pages, process_pdf::TextMode::native);
    ASSERT_EQ(pages.size(), 3u);
    EXPECT_EQ(pages[2].native_cells, 2u);
    EXPECT_EQ(pages[2].no_mapped_words, 2u);
    EXPECT_EQ(pages[2].ocr_calls, 0u);
    EXPECT_EQ(pages[2].ocr_retries, 0u);
    const fs::path run = "output/debug/read";
    const auto report = nlohmann::json::parse(std::ifstream(run / "report.json"));
    EXPECT_EQ(report.at("nativeCells"), 3);
    EXPECT_EQ(report.at("noMappedWords"), 5);
    EXPECT_EQ(report.at("skippedEmpty"), 0);
    EXPECT_EQ(report.at("pages").at(0).at("textMode"), "native");
    const auto& last = report.at("pages").at(2);
    EXPECT_EQ(last.at("textMode"), "native");
    EXPECT_EQ(last.at("textSource"), "native");
    EXPECT_EQ(last.at("mappedWords"), 3);
    EXPECT_EQ(last.at("coverage"), nullptr);
    EXPECT_EQ(report.at("skippedCells"), 5);
    EXPECT_EQ(report.at("ocrCalls"), 0);
    const auto& cells = report.at("pages").at(2).at("tables").at(0).at("cells");
    ASSERT_EQ(cells.size(), 4u);
    for (const auto& cell : cells) {
        EXPECT_TRUE(cell.at("attempts").empty());
        EXPECT_EQ(cell.at("nativeRejected"), false);
        EXPECT_EQ(cell.at("coverage"), nullptr);
        EXPECT_EQ(cell.at("coverageReason"), nullptr);
        if (cell.at("row") == 1)
            EXPECT_EQ(cell.at("nativeText"), cell.at("finalText"));
        else
            EXPECT_EQ(cell.at("nativeText"), nullptr);
        EXPECT_EQ(cell.at("outcome"), cell.at("row") == 1 ? "native" : "noMappedWords");
    }
    EXPECT_EQ(result.at(2).tables.at(0),
              (tables_to_json::Table{{"Итого:\n001,2", "12"}, {"", ""}}));
    std::ostringstream out;
    process_pdf::write_result(
        out, process_pdf::process_pdf("read.pdf", 1, process_pdf::TextMode::native));
    std::ifstream saved(run / "20_result.json");
    EXPECT_EQ(std::string(std::istreambuf_iterator<char>(saved), {}), out.str());
    for (const auto* file : {"12_removed_borders.pdf", "13_cleaned.pdf",
                             "15a_artifact_ocr_regions.pdf", "18_ocr_retries.pdf"}) {
        const auto doc = pdf::open_document(run / file);
        ASSERT_EQ(doc->pages(), 3);
        auto page = pdf::load_page(*doc, 2);
        const auto text = page->text().to_utf8();
        EXPECT_THAT(std::string(text.begin(), text.end()), HasSubstr("skipped: native"));
    }
}

TEST(DebugOcr, WritesAlignedPagesInOrderWithUnchangedValuesAndCallCounts) {
    test_support::WorkingDirectory directory;
    make_document();
    std::vector<process_pdf::PageMetrics> baseline, traced;
    const auto plain = process_pdf::measure_pdf("read.pdf", 1, baseline);
    EXPECT_FALSE(fs::exists("output"));
    const auto detailed = debug::trace_pdf("read.pdf", &traced);
    ASSERT_EQ(detailed.size(), 3u);
    ASSERT_EQ(plain.size(), detailed.size());
    ASSERT_EQ(baseline.size(), traced.size());
    ASSERT_EQ(traced.size(), 3u);
    for (size_t i = 0; i < plain.size(); ++i) {
        EXPECT_EQ(plain[i].tables, detailed[i].tables);
        EXPECT_EQ(baseline[i].ocr_calls, traced[i].ocr_calls);
        EXPECT_EQ(baseline[i].ocr_retries, traced[i].ocr_retries);
    }
    EXPECT_EQ(traced[1].ocr_calls, 0u);
    EXPECT_EQ(traced[2].ocr_calls - traced[2].ocr_retries, 2u);
    const fs::path run = "output/debug/read";
    const auto report = nlohmann::json::parse(std::ifstream(run / "report.json"));
    const auto& details = report.at("pages");
    EXPECT_EQ(details[0].at("textSource"), "none");
    EXPECT_EQ(details[1].at("textSource"), "native");
    EXPECT_EQ(details[2].at("textSource"), "mixed");
    EXPECT_EQ(details[2].at("textMode"), "automatic");
    EXPECT_EQ(details[2].at("acceptedOcrCells"), 2);
    EXPECT_EQ(details[2].at("coverage").at("incomplete"), 1);
    const auto& cells = details[2].at("tables").at(0).at("cells");
    ASSERT_EQ(cells.size(), 4u);
    EXPECT_EQ(cells[0].at("mappedWords"), 2);
    EXPECT_EQ(cells[1].at("nativeText"), "12");
    EXPECT_EQ(cells[1].at("coverage"), "incomplete");
    EXPECT_EQ(cells[1].at("coverageReason"), "uncoveredInk");
    EXPECT_EQ(cells[1].at("finalText"), "12 345");
    EXPECT_EQ(cells[2].at("coverage"), "confirmedEmpty");
    EXPECT_EQ(cells[2].at("coverageReason"), "blankInterior");
    EXPECT_EQ(cells[3].at("nativeText"), nullptr);
    EXPECT_EQ(cells[3].at("coverageReason"), "inkWithoutWords");
    EXPECT_EQ(cells[1].at("attempts").size() + cells[3].at("attempts").size(), traced[2].ocr_calls);
    for (const std::string file :
         {"12_removed_borders.pdf", "13_cleaned.pdf", "14_text_source.pdf", "15_ocr_regions.pdf",
          "16_ocr_result.pdf", "17_ocr_confidence.pdf", "18_ocr_retries.pdf"}) {
        SCOPED_TRACE(file);
        const auto doc = pdf::open_document(run / file);
        ASSERT_EQ(doc->pages(), 3);
        for (int i = 0; i < 3; ++i) {
            SCOPED_TRACE(i);
            auto page = pdf::load_page(*doc, i);
            const auto bytes = page->text().to_utf8();
            const std::string text(bytes.begin(), bytes.end());
            EXPECT_THAT(text, HasSubstr("Page " + std::to_string(i + 1)));
            if (!i) {
                EXPECT_THAT(text, HasSubstr("skipped"));
                continue;
            }
            if (file >= "14") {
                EXPECT_THAT(text, HasSubstr("T1"));
                EXPECT_THAT(text, HasSubstr("R2C2"));
                if (i == 1) {
                    EXPECT_THAT(text, HasSubstr("OCR skipped"));
                }
            }
            if (i != 2) continue;
            const pdf::Renderer renderer;
            auto render = renderer.render(*page, 300, "Cannot render OCR trace");
            const auto image = pdf::pixel_view(render);
            const auto rule = image.at<cv::Vec3b>(270, 750);
            if (file == "12_removed_borders.pdf") {
                EXPECT_GT(rule[2], rule[0] + 100);
            } else if (file == "13_cleaned.pdf") {
                EXPECT_EQ(rule, cv::Vec3b(255, 255, 255));
                EXPECT_LT(cv::mean(image(cv::Rect(895, 670, 230, 65)))[0], 235);
            } else if (file == "14_text_source.pdf") {
                const auto native = image.at<cv::Vec3b>(160, 260);
                const auto ocr = image.at<cv::Vec3b>(600, 900);
                EXPECT_GT(native[1], native[2] + 20);
                EXPECT_GT(ocr[0], ocr[2] + 30);
                EXPECT_THAT(text, HasSubstr("PDF rejected"));
            } else if (file == "15_ocr_regions.pdf") {
                const auto roi = image(cv::Rect(840, 600, 370, 200));
                cv::Mat blue;
                cv::inRange(roi, cv::Scalar(160, 60, 0), cv::Scalar(255, 180, 120), blue);
                EXPECT_GT(cv::countNonZero(blue), 300);
            } else if (file == "16_ocr_result.pdf") {
                EXPECT_THAT(text, HasSubstr("Итого:"));
                EXPECT_THAT(text, HasSubstr("001,2"));
                EXPECT_THAT(text, HasSubstr("12345"));
            }
        }
    }
}
} // namespace
