#include "pipeline/pdf_extract_tables.h"
#include "quality/compare.h"
#include "quality/report.h"
#include "support/working_directory.h"
#include <cairo/cairo-pdf.h>
#include <gtest/gtest.h>
#include <sstream>

namespace {
using Surface = std::unique_ptr<cairo_surface_t, decltype(&cairo_surface_destroy)>;
using Context = std::unique_ptr<cairo_t, decltype(&cairo_destroy)>;

void label(cairo_t* cr, double x, double y, const char* text) {
    cairo_select_font_face(cr, "DejaVu Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(cr, 22);
    cairo_move_to(cr, x, y);
    cairo_show_text(cr, text);
}

void draw_corpus() {
    Surface pdf(cairo_pdf_surface_create("corpus.pdf", 500, 400), cairo_surface_destroy);
    Context context(cairo_create(pdf.get()), cairo_destroy);
    auto* cr = context.get();
    cairo_set_line_width(cr, 1);
    // Two tables. The lower one has a spanning header.
    for (int y : {20, 220}) {
        cairo_rectangle(cr, 20, y, 460, 160);
        cairo_move_to(cr, 20, y + 80);
        cairo_line_to(cr, 480, y + 80);
        cairo_move_to(cr, 250, y == 20 ? y : y + 80);
        cairo_line_to(cr, 250, y + 160);
        cairo_stroke(cr);
    }
    label(cr, 45, 68, "Цена");
    label(cr, 280, 68, "Price");
    label(cr, 45, 148, "0012");
    label(cr, 45, 268, "Total");
    label(cr, 45, 348, "Рубль");
    label(cr, 280, 348, "42");
    cairo_show_page(cr);
    // Repeat the mixed page with a small break in the outer rule.
    for (bool damaged : {false, true}) {
        cairo_save(cr);
        cairo_rectangle(cr, 20, 70, 450, 100);
        for (int x : {170, 320}) {
            cairo_move_to(cr, x, 70);
            cairo_line_to(cr, x, 170);
        }
        cairo_stroke(cr);
        if (damaged) {
            cairo_set_source_rgb(cr, 1, 1, 1);
            cairo_rectangle(cr, 90, 68, 1, 4);
            cairo_fill(cr);
        }
        cairo_set_source_rgb(cr, 0, 0, 0);
        label(cr, 45, 125, "Item");
        Surface image(cairo_image_surface_create(CAIRO_FORMAT_RGB24, 500, 240),
                      cairo_surface_destroy);
        Context raster(cairo_create(image.get()), cairo_destroy);
        cairo_set_source_rgb(raster.get(), 1, 1, 1);
        cairo_paint(raster.get());
        cairo_scale(raster.get(), 4, 4);
        cairo_set_source_rgb(raster.get(), 0.78, 0.78, 0.78);
        label(raster.get(), 10, 35, "12345");
        cairo_translate(cr, 185, 90);
        cairo_scale(cr, 0.25, 0.25);
        cairo_set_source_surface(cr, image.get(), 0, 0);
        cairo_paint(cr);
        cairo_restore(cr);
        cairo_show_page(cr);
    }
    cairo_surface_finish(pdf.get());
    ASSERT_EQ(cairo_status(cr), CAIRO_STATUS_SUCCESS);
    ASSERT_EQ(cairo_surface_status(pdf.get()), CAIRO_STATUS_SUCCESS);
}

TEST(QualityCorpus, MatchesIndependentLabelsWithParallelWorkers) {
    using namespace parsing::process_pdf;
    test_support::WorkingDirectory directory;
    ASSERT_NO_FATAL_FAILURE(draw_corpus());
    const auto truth = nlohmann::json::parse(R"([
        {"page":1,"table":[["Цена","Price"],["0012",""]]},
        {"page":1,"table":[["Total"],["Рубль","42"]]},
        {"page":2,"table":[["Item","12345",""]]},
        {"page":3,"table":[["Item","12345",""]]}
    ])");
    std::vector<PageMetrics> pages;
    std::ostringstream out;
    write_result(out, measure_pdf("corpus.pdf", 2, pages));
    const auto report = quality::compare(truth, nlohmann::json::parse(out.str()));
    // The original pipeline loses Item at the broken border. Keep the label in
    // the reference and allow recovery, but no unrelated errors.
    const auto& differences = report.at("differences");
    ASSERT_LE(differences.size(), 1u) << report.dump(2);
    if (!differences.empty()) {
        const auto& issue = differences.front();
        EXPECT_EQ(issue.at("page"), 3);
        EXPECT_EQ(issue.at("type"), "missing_cell");
        EXPECT_EQ(issue.at("expected"), "Item");
        EXPECT_EQ(report.at("lostNonemptyCells"), 1);
    }
    EXPECT_EQ(report.at("cer"), 0);
    EXPECT_EQ(report.at("numericAccuracy"), 1);
    ASSERT_EQ(pages.size(), 3u);
    EXPECT_EQ(pages[0].native_cells, 6u);
    EXPECT_EQ(pages[0].skipped_empty, 1u);
    EXPECT_EQ(pages[0].ocr_calls, 0u);
    EXPECT_EQ(pages[1].native_cells, 1u);
    EXPECT_EQ(pages[1].skipped_empty, 1u);
    EXPECT_EQ(pages[1].ocr_calls, 1u);
    EXPECT_EQ(pages[1].ocr_retries, 0u);
    EXPECT_EQ(pages[1].recovered_pale_cells, 1u);
    EXPECT_EQ(pages[1].recognized_pale_cells, 1u);
    EXPECT_EQ(pages[1].changed_retry_cells, 0u);
}
} // namespace

TEST(QualityCorpus, ReadsOutlinedDigitsBesideVariableWidthDivider) {
    using namespace parsing::process_pdf;
    test_support::WorkingDirectory directory;
    Surface pdf(cairo_pdf_surface_create("divider.pdf", 400, 180), cairo_surface_destroy);
    Context context(cairo_create(pdf.get()), cairo_destroy);
    auto* cr = context.get();
    cairo_set_line_width(cr, 1);
    cairo_rectangle(cr, 20, 40, 360, 100);
    cairo_move_to(cr, 200, 40);
    cairo_line_to(cr, 200, 140);
    cairo_stroke(cr);
    cairo_rectangle(cr, 199, 65, 2, 50);
    cairo_fill(cr);
    cairo_select_font_face(cr, "DejaVu Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(cr, 22);
    cairo_move_to(cr, 210, 100);
    cairo_text_path(cr, "12345");
    cairo_fill(cr);
    cairo_show_page(cr);
    cairo_surface_finish(pdf.get());
    ASSERT_EQ(cairo_surface_status(pdf.get()), CAIRO_STATUS_SUCCESS);
    std::ostringstream out;
    write_result(out, process_pdf("divider.pdf", 2));
    EXPECT_EQ(nlohmann::json::parse(out.str()),
              nlohmann::json::parse(R"([{"page":1,"table":[["","12345"]]}])"));
}

TEST(QualityCorpus, ReadsOutlinedSingleDigitAndWordWithoutRetryingEmptyCells) {
    using namespace parsing::process_pdf;
    test_support::WorkingDirectory directory;
    Surface pdf(cairo_pdf_surface_create("modes.pdf", 500, 180), cairo_surface_destroy);
    Context context(cairo_create(pdf.get()), cairo_destroy);
    auto* cr = context.get();
    cairo_set_line_width(cr, 1);
    cairo_rectangle(cr, 25, 40, 450, 100);
    for (int x : {175, 325}) {
        cairo_move_to(cr, x, 40);
        cairo_line_to(cr, x, 140);
    }
    cairo_stroke(cr);
    cairo_select_font_face(cr, "DejaVu Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(cr, 16);
    cairo_move_to(cr, 90, 95);
    cairo_text_path(cr, "1");
    cairo_move_to(cr, 360, 95);
    cairo_text_path(cr, "Москва");
    cairo_fill(cr);
    cairo_show_page(cr);
    cairo_surface_finish(pdf.get());
    ASSERT_EQ(cairo_surface_status(pdf.get()), CAIRO_STATUS_SUCCESS);
    std::vector<PageMetrics> pages;
    std::ostringstream out;
    write_result(out, measure_pdf("modes.pdf", 2, pages));
    EXPECT_EQ(nlohmann::json::parse(out.str()),
              nlohmann::json::parse(R"([{"page":1,"table":[["1","","Москва"]]}])"));
    ASSERT_EQ(pages.size(), 1u);
    EXPECT_EQ(pages.front().ocr_calls, 2u);
    EXPECT_EQ(pages.front().skipped_empty, 1u);
    EXPECT_EQ(pages.front().ocr_retries, 0u);
}

TEST(QualityCorpus, RetriesOnlyAmbiguousOutlinedTextBesideNativeAndBlankCells) {
    using namespace parsing::process_pdf;
    test_support::WorkingDirectory directory;
    Surface pdf(cairo_pdf_surface_create("retry.pdf", 400, 180), cairo_surface_destroy);
    Context context(cairo_create(pdf.get()), cairo_destroy);
    auto* cr = context.get();
    cairo_rectangle(cr, 20, 40, 360, 100);
    for (int x : {140, 260}) {
        cairo_move_to(cr, x, 40);
        cairo_line_to(cr, x, 140);
    }
    cairo_stroke(cr);
    label(cr, 35, 28, "OUTSIDE");
    label(cr, 35, 95, "0012");
    cairo_set_font_size(cr, 6.72);
    cairo_move_to(cr, 180, 95);
    cairo_text_path(cr, "Ж");
    cairo_fill(cr);
    cairo_show_page(cr);
    cairo_surface_finish(pdf.get());
    ASSERT_EQ(cairo_surface_status(pdf.get()), CAIRO_STATUS_SUCCESS);
    std::vector<PageMetrics> pages;
    std::ostringstream out;
    const auto result = measure_pdf("retry.pdf", 2, pages);
    write_result(out, result);
    std::ostringstream ordinary;
    write_result(ordinary, process_pdf("retry.pdf", 2));
    EXPECT_EQ(out.str(), ordinary.str());
    const auto report = quality::make_report(result, pages, 2, 0);
    EXPECT_EQ(report.at("result"), nlohmann::json::parse(ordinary.str()));
    EXPECT_EQ(report.at("omittedNativeWords"), 1);
    EXPECT_EQ(report.at("detectedCells"), 3);
    EXPECT_EQ(report.at("exportedCells"), 3);
    EXPECT_EQ(report.at("retriedCells"), 1);
    EXPECT_EQ(report.dump().find("OUTSIDE"), std::string::npos);
    ASSERT_EQ(pages.size(), 1u);
    const auto& page = pages.front();
    EXPECT_EQ(page.native_cells, 1u);
    EXPECT_EQ(page.skipped_empty, 1u);
    EXPECT_EQ(page.retried_cells, 1u);
    EXPECT_GE(page.ocr_retries, 1u);
    EXPECT_LE(page.ocr_retries, 2u);
    EXPECT_EQ(page.ocr_calls, 1 + page.ocr_retries);
    const auto row = nlohmann::json::parse(out.str()).at(0).at("table").at(0);
    ASSERT_EQ(row.size(), 3u);
    EXPECT_EQ(row[0], "0012");
    EXPECT_NE(row[1], "");
    EXPECT_EQ(row[2], "");
}

TEST(QualityCorpus, KeepsRepeatedSignedCodesInTheirOwnCellsBelowASpanningHeader) {
    using namespace parsing::process_pdf;
    test_support::WorkingDirectory directory;
    Surface pdf(cairo_pdf_surface_create("codes.pdf", 360, 200), cairo_surface_destroy);
    Context context(cairo_create(pdf.get()), cairo_destroy);
    auto* cr = context.get();
    cairo_set_line_width(cr, 1);
    cairo_rectangle(cr, 15, 10, 330, 180);
    for (int y : {70, 130}) {
        cairo_move_to(cr, 15, y);
        cairo_line_to(cr, 345, y);
    }
    for (int x : {125, 235}) {
        cairo_move_to(cr, x, 70);
        cairo_line_to(cr, x, 190);
    }
    cairo_stroke(cr);
    label(cr, 35, 48, "Code");
    label(cr, 35, 108, "-0012");
    label(cr, 255, 108, "-0012");
    label(cr, 145, 168, "+0012");
    cairo_show_page(cr);
    cairo_surface_finish(pdf.get());
    ASSERT_EQ(cairo_surface_status(pdf.get()), CAIRO_STATUS_SUCCESS);

    std::ostringstream out;
    std::vector<PageMetrics> pages;
    write_result(out, measure_pdf("codes.pdf", 1, pages));
    EXPECT_EQ(nlohmann::json::parse(out.str()), nlohmann::json::parse(R"([
        {"page":1,"table":[["Code"],["-0012","","-0012"],["","+0012",""]]}
    ])"));
    ASSERT_EQ(pages.size(), 1u);
    EXPECT_EQ(pages.front().native_cells, 4u);
    EXPECT_EQ(pages.front().skipped_empty, 3u);
    EXPECT_EQ(pages.front().ocr_calls, 0u);
}

TEST(QualityCorpus, PreservesNativeCodesAndOutlinedNumbersAcrossSpans) {
    using namespace parsing::process_pdf;
    test_support::WorkingDirectory directory;
    Surface pdf(cairo_pdf_surface_create("columns.pdf", 500, 440), cairo_surface_destroy);
    Context context(cairo_create(pdf.get()), cairo_destroy);
    auto* cr = context.get();
    cairo_set_line_width(cr, 1);
    cairo_rectangle(cr, 20, 20, 460, 400);
    for (int y : {100, 180, 260, 340}) {
        cairo_move_to(cr, y == 180 ? 170 : 20, y);
        cairo_line_to(cr, 480, y);
    }
    for (int x : {170, 330}) {
        cairo_move_to(cr, x, 100);
        cairo_line_to(cr, x, 420);
    }
    cairo_stroke(cr);
    label(cr, 40, 70, "Header");
    label(cr, 40, 150, "АБ-001");
    label(cr, 40, 310, "00123");
    label(cr, 40, 390, "ООО");
    int y = 150;
    for (const char* number : {"12345", "23456", "34567", "45678"}) {
        cairo_move_to(cr, 190, y);
        cairo_text_path(cr, number);
        cairo_fill(cr);
        label(cr, 350, y, y == 390 ? "AБ-001" : "12.50");
        y += 80;
    }
    cairo_show_page(cr);
    cairo_surface_finish(pdf.get());
    const auto truth = nlohmann::json::parse(
        R"([{"page":1,"table":[["Header"],["АБ-001","12345","12.50"],["23456","12.50"],["00123","34567","12.50"],["ООО","45678","AБ-001"]]}])");
    std::ostringstream out;
    std::vector<PageMetrics> pages;
    write_result(out, measure_pdf("columns.pdf", 2, pages));
    const auto actual = nlohmann::json::parse(out.str());
    const auto report = quality::compare(truth, actual);
    EXPECT_EQ(report.at("numericAccuracy"), 1) << report.dump();
    EXPECT_EQ(report.at("cellExactMatch"), 1) << actual.dump();
    EXPECT_EQ(actual, truth);
    ASSERT_EQ(pages.size(), 1u);
    EXPECT_EQ(pages.front().native_cells, 8u);
}
