#include "pipeline/pdf_extract_tables.h"
#include "pdf/raster_writer.h"
#include "support/pdf_fixture.h"
#include "support/working_directory.h"
#include <gtest/gtest.h>
#include <opencv2/imgproc.hpp>
#include <nlohmann/json.hpp>
#include <cairo/cairo-pdf.h>
#include <fstream>
#include <memory>
#include <sstream>

using namespace parsing::process_pdf;
using Json = nlohmann::ordered_json;

namespace {
void fixture(const fs::path& path, bool tables) {
    const std::unique_ptr<cairo_surface_t, decltype(&cairo_surface_destroy)> pdf(
        cairo_pdf_surface_create(path.c_str(), 600, 400), cairo_surface_destroy);
    const std::unique_ptr<cairo_t, decltype(&cairo_destroy)> context(cairo_create(pdf.get()),
                                                                     cairo_destroy);
    for (int page = 0; page < 3; ++page) {
        cairo_set_source_rgb(context.get(), 1, 1, 1);
        cairo_paint(context.get());
        if (tables && page != 1) {
            cairo_set_source_rgb(context.get(), 0, 0, 0);
            cairo_select_font_face(context.get(), "DejaVu Sans", CAIRO_FONT_SLANT_NORMAL,
                                   CAIRO_FONT_WEIGHT_NORMAL);
            cairo_set_font_size(context.get(), 16);
            cairo_move_to(context.get(), 150, 210);
            cairo_show_text(context.get(), page == 0 ? "FIRST" : "LAST");
            cairo_set_line_width(context.get(), 1);
            cairo_rectangle(context.get(), 50, 50, 500, 300);
            cairo_stroke(context.get());
        }
        cairo_show_page(context.get());
    }
    ASSERT_EQ(cairo_status(context.get()), CAIRO_STATUS_SUCCESS);
    cairo_surface_finish(pdf.get());
    ASSERT_EQ(cairo_surface_status(pdf.get()), CAIRO_STATUS_SUCCESS) << "Cannot write fixture";
}

Json capture_json(const fs::path& path, size_t workers = 2) {
    std::ostringstream output;
    const auto result = process_pdf(path, workers);
    write_result(output, result);
    return Json::parse(output.str());
}

TEST(ProcessPdf, StructuralTieKeepsFramesAndRecoversSeparatePaleRow) {
    test_support::WorkingDirectory directory;
    parsing::pdf::Surface surface(cairo_pdf_surface_create("tie.pdf", 192, 115.2),
                                  cairo_surface_destroy);
    parsing::pdf::Context context(cairo_create(surface.get()), cairo_destroy);
    cv::Mat image(480, 800, CV_8U, cv::Scalar(255));
    for (int x : {80, 480}) cv::rectangle(image, {x, 50}, {x + 240, 180}, 0, 2);
    cv::line(image, {320, 110}, {480, 110}, 0, 2);
    cv::rectangle(image, {80, 260}, {720, 420}, 205, 3);
    cv::line(image, {340, 260}, {340, 420}, 205, 3);
    parsing::pdf::append_page(surface.get(), context.get(), image, 192, 115.2);
    cairo_surface_finish(surface.get());
    parsing::pdf::check_cairo(cairo_surface_status(surface.get()));
    std::vector<PageMetrics> metrics;
    auto pages = measure_pdf("tie.pdf", 2, metrics);
    ASSERT_EQ(metrics.size(), 1u);
    EXPECT_TRUE(metrics.front().adaptive);
    ASSERT_EQ(metrics.front().components.size(), 2u);
    EXPECT_EQ(metrics.front().components[0].confidence,
              parsing::tables_to_json::Confidence::ambiguous);
    EXPECT_EQ(metrics.front().components[1].confidence,
              parsing::tables_to_json::Confidence::strong);
    std::ostringstream out;
    write_result(out, pages);
    auto actual = Json::parse(out.str());
    EXPECT_EQ(actual, capture_json("tie.pdf", 1));
    EXPECT_EQ(actual,
              Json::parse(R"([{"page":1,"table":[["",""]]},{"page":1,"table":[["",""]]}])"));
}

TEST(ProcessPdf, SerializesStringsAndCountsRetainedPagesWithoutCells) {
    ProcessingResult sample(3);
    sample[0].kept = true;
    sample[2].kept = true;
    sample[2].tables = {{{"001", "quote\"", "line\nnext", "Текст"}}};
    std::ostringstream serialized;
    write_result(serialized, sample);
    EXPECT_EQ(Json::parse(serialized.str()),
              Json::array({{{"page", 2}, {"table", sample[2].tables.front()}}}));
}

TEST(ProcessPdf, PreservesFilteredPageOrderWithSerialAndParallelWorkers) {
    test_support::WorkingDirectory directory;
    const fs::path input = "scan with spaces;test.pdf";
    ASSERT_NO_FATAL_FAILURE(fixture(input, true));
    const auto tables = capture_json(input, 2);
    const auto expected = Json::parse(R"([
        {"page": 1, "table": [["FIRST"]]},
        {"page": 2, "table": [["LAST"]]}
    ])");
    EXPECT_EQ(tables, expected);
    EXPECT_FALSE(fs::exists("output"));
    EXPECT_EQ(capture_json(input, 1), tables);
}

TEST(ProcessPdf, CombinesNativeAndPaleOutlinedTextWithoutOutsideWords) {
    test_support::WorkingDirectory directory;
    ASSERT_NO_THROW(test_support::create_mixed_text_fixture("mixed.pdf"));
    EXPECT_EQ(capture_json("mixed.pdf"),
              Json::parse(R"([{"page":1,"table":[["001-O0","12345",""]]}])"));
}

TEST(ProcessPdf, AssessesStyledMergedCellsAndAnIndependentRasterTableBeforeOcr) {
    test_support::WorkingDirectory directory;
    parsing::pdf::Surface pdf(cairo_pdf_surface_create("styles.pdf", 400, 320),
                              cairo_surface_destroy);
    parsing::pdf::Context context(cairo_create(pdf.get()), cairo_destroy);
    auto* cr = context.get();
    cairo_set_source_rgb(cr, 0.92, 0.92, 0.92);
    cairo_rectangle(cr, 20, 20, 360, 60);
    cairo_fill(cr);
    cairo_set_source_rgb(cr, 0, 0, 0);
    cairo_set_line_width(cr, 1);
    cairo_rectangle(cr, 20, 20, 360, 120);
    cairo_move_to(cr, 20, 80);
    cairo_line_to(cr, 380, 80);
    cairo_move_to(cr, 200, 80);
    cairo_line_to(cr, 200, 140);
    cairo_stroke(cr);
    cairo_select_font_face(cr, "DejaVu Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
    cairo_set_font_size(cr, 18);
    cairo_move_to(cr, 45, 59);
    cairo_show_text(cr, "SUM");
    cairo_rectangle(cr, 45, 61, 48, 1); // Underline inside the text box.
    cairo_fill(cr);
    cairo_move_to(cr, 45, 120);
    cairo_show_text(cr, "m");
    cairo_set_font_size(cr, 11);
    cairo_move_to(cr, 67, 113);
    cairo_show_text(cr, "2");

    parsing::pdf::Surface image(cairo_image_surface_create(CAIRO_FORMAT_RGB24, 1600, 480),
                                cairo_surface_destroy);
    parsing::pdf::Context raster(cairo_create(image.get()), cairo_destroy);
    auto* scan = raster.get();
    cairo_scale(scan, 4, 4);
    cairo_set_source_rgb(scan, 1, 1, 1);
    cairo_paint(scan);
    cairo_set_source_rgb(scan, 0, 0, 0);
    cairo_set_line_width(scan, 1);
    cairo_rectangle(scan, 20, 10, 360, 100);
    cairo_move_to(scan, 200, 10);
    cairo_line_to(scan, 200, 110);
    cairo_stroke(scan);
    cairo_set_font_size(scan, 22);
    cairo_move_to(scan, 45, 70);
    cairo_show_text(scan, "12345");
    cairo_translate(cr, 0, 180);
    cairo_scale(cr, 0.25, 0.25);
    cairo_set_source_surface(cr, image.get(), 0, 0);
    cairo_paint(cr);
    cairo_show_page(cr);
    cairo_surface_finish(pdf.get());
    parsing::pdf::check_cairo(cairo_surface_status(pdf.get()));

    std::vector<PageMetrics> pages;
    const auto result = measure_pdf("styles.pdf", 1, pages);
    const auto& tables = result.at(0).tables;
    ASSERT_EQ(tables.size(), 2u);
    EXPECT_EQ(tables[0], (parsing::tables_to_json::Table{{"SUM"}, {"m 2", ""}}));
    EXPECT_EQ(tables[1], (parsing::tables_to_json::Table{{"12345", ""}}));
    const auto& page = pages.at(0);
    ASSERT_EQ(page.coverage.size(), 2u);
    for (const auto& table : page.coverage) {
        EXPECT_EQ(table.count(Coverage::confirmed_empty), 1u);
        if (table.cells.size() == 3) {
            EXPECT_EQ(table.count(Coverage::reliable_native), 2u);
            EXPECT_EQ(table.count(Coverage::missing_text), 0u);
        } else {
            EXPECT_EQ(table.cells.size(), 2u);
            EXPECT_EQ(table.count(Coverage::reliable_native), 0u);
            EXPECT_EQ(table.count(Coverage::missing_text), 1u);
        }
    }
    EXPECT_EQ(page.detected_cells, 5u);
    EXPECT_EQ(page.native_cells, 2u);
    EXPECT_EQ(page.ocr_calls - page.ocr_retries, 1u);
    EXPECT_EQ(page.skipped_empty, 2u);
}

TEST(ProcessPdf, DoesNotTrustNativeDigitsWithAnOutlinedMinus) {
    test_support::WorkingDirectory directory;
    parsing::pdf::Surface pdf(cairo_pdf_surface_create("sign.pdf", 300, 120),
                              cairo_surface_destroy);
    parsing::pdf::Context context(cairo_create(pdf.get()), cairo_destroy);
    auto* cr = context.get();
    cairo_rectangle(cr, 10, 10, 280, 100);
    cairo_stroke(cr);
    cairo_set_font_size(cr, 22);
    cairo_move_to(cr, 60, 70);
    cairo_show_text(cr, "12345678");
    cairo_rectangle(cr, 46, 62, 10, 2);
    cairo_fill(cr);
    cairo_show_page(cr);
    cairo_surface_finish(pdf.get());
    parsing::pdf::check_cairo(cairo_surface_status(pdf.get()));
    std::vector<PageMetrics> pages;
    const auto result = measure_pdf("sign.pdf", 1, pages);
    ASSERT_EQ(pages.size(), 1u);
    EXPECT_EQ(pages[0].native_cells, 0u);
    ASSERT_EQ(pages[0].coverage.size(), 1u);
    const auto& cell = pages[0].coverage.front().cells.at(0);
    EXPECT_EQ(cell.state, Coverage::incomplete);
    EXPECT_EQ(cell.reason, "detachedSign");
    EXPECT_EQ(pages[0].ocr_calls - pages[0].ocr_retries, 1u);
    ASSERT_EQ(result.at(0).tables.size(), 1u);
    EXPECT_EQ(result[0].tables[0], (parsing::tables_to_json::Table{{"- 12345678"}}));
    const auto native = measure_pdf("sign.pdf", 1, pages, TextMode::native);
    EXPECT_EQ(native.at(0).tables.at(0), (parsing::tables_to_json::Table{{"12345678"}}));
    EXPECT_EQ(pages.at(0).ocr_calls, 0u);
}

TEST(ProcessPdf, ReadsVeryPaleOutlinesWithDarkAndPaleRules) {
    test_support::WorkingDirectory directory;
    const std::unique_ptr<cairo_surface_t, decltype(&cairo_surface_destroy)> pdf(
        cairo_pdf_surface_create("pale.pdf", 340, 150), cairo_surface_destroy);
    const std::unique_ptr<cairo_t, decltype(&cairo_destroy)> context(cairo_create(pdf.get()),
                                                                     cairo_destroy);
    auto* cr = context.get();
    for (double shade : {0.0, 0.84}) {
        cairo_set_source_rgb(cr, shade, shade, shade);
        cairo_set_line_width(cr, 0.7);
        cairo_rectangle(cr, 20, 25, 300, 100);
        cairo_move_to(cr, 170, 25);
        cairo_line_to(cr, 170, 125);
        cairo_stroke(cr);
        cairo_select_font_face(cr, "DejaVu Sans", CAIRO_FONT_SLANT_NORMAL,
                               CAIRO_FONT_WEIGHT_NORMAL);
        cairo_set_font_size(cr, 22);
        cairo_set_source_rgb(cr, 0.91, 0.91, 0.91);
        cairo_move_to(cr, 45, 85);
        cairo_text_path(cr, "12345");
        cairo_fill(cr);
        cairo_show_page(cr);
    }
    cairo_surface_finish(pdf.get());
    ASSERT_EQ(cairo_surface_status(pdf.get()), CAIRO_STATUS_SUCCESS);
    const auto expected =
        Json::parse(R"([{"page":1,"table":[["12345",""]]},{"page":2,"table":[["12345",""]]}])");
    std::vector<PageMetrics> pages;
    const auto result = measure_pdf("pale.pdf", 2, pages);
    std::ostringstream out;
    write_result(out, result);
    EXPECT_EQ(Json::parse(out.str()), expected);
    EXPECT_EQ(capture_json("pale.pdf", 1), expected);
    ASSERT_EQ(pages.size(), 2u);
    ASSERT_FALSE(pages[0].adaptive);
    EXPECT_EQ(pages[0].coverage.at(0).count(Coverage::uncertain), 1u);
    EXPECT_EQ(pages[0].recovered_pale_cells, 1u);
    EXPECT_TRUE(pages[1].adaptive);
    EXPECT_EQ(pages[1].coverage.at(0).count(Coverage::missing_text), 1u);
    for (const auto& page : pages) {
        EXPECT_EQ(page.coverage.at(0).count(Coverage::confirmed_empty), 1u);
        EXPECT_EQ(page.recognized_pale_cells, 1u);
    }
}

TEST(ProcessPdf, ReadsOutlinedDecimalAndSkipsEmptyCellWithThickDivider) {
    test_support::WorkingDirectory directory;
    const std::unique_ptr<cairo_surface_t, decltype(&cairo_surface_destroy)> pdf(
        cairo_pdf_surface_create("decimal.pdf", 400, 180), cairo_surface_destroy);
    const std::unique_ptr<cairo_t, decltype(&cairo_destroy)> context(cairo_create(pdf.get()),
                                                                     cairo_destroy);
    auto* cr = context.get();
    cairo_set_line_width(cr, 0.5);
    cairo_rectangle(cr, 20, 40, 360, 100);
    cairo_stroke(cr);
    cairo_set_line_width(cr, 3);
    cairo_move_to(cr, 200, 40);
    cairo_line_to(cr, 200, 140);
    cairo_stroke(cr);
    cairo_select_font_face(cr, "DejaVu Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(cr, 22);
    cairo_move_to(cr, 24, 100);
    cairo_text_path(cr, "-12.50");
    cairo_fill(cr);
    cairo_show_page(cr);
    cairo_surface_finish(pdf.get());
    ASSERT_EQ(cairo_surface_status(pdf.get()), CAIRO_STATUS_SUCCESS);
    EXPECT_EQ(capture_json("decimal.pdf"), Json::parse(R"([{"page":1,"table":[["-12.50",""]]}])"));
}

TEST(ProcessPdf, DamagedOuterRuleKeepsWordsInSeparateCells) {
    test_support::WorkingDirectory directory;
    const std::unique_ptr<cairo_surface_t, decltype(&cairo_surface_destroy)> pdf(
        cairo_pdf_surface_create("broken.pdf", 400, 180), cairo_surface_destroy);
    const std::unique_ptr<cairo_t, decltype(&cairo_destroy)> context(cairo_create(pdf.get()),
                                                                     cairo_destroy);
    auto* cr = context.get();
    cairo_set_line_width(cr, 1);
    cairo_rectangle(cr, 20, 40, 360, 100);
    cairo_move_to(cr, 200, 40);
    cairo_line_to(cr, 200, 140);
    cairo_stroke(cr);
    cairo_set_source_rgb(cr, 1, 1, 1);
    for (int x : {100, 300}) cairo_rectangle(cr, x, 38, 1, 4);
    cairo_fill(cr);
    cairo_set_source_rgb(cr, 0, 0, 0);
    cairo_set_font_size(cr, 18);
    cairo_move_to(cr, 65, 90);
    cairo_show_text(cr, "0012");
    cairo_move_to(cr, 260, 90);
    cairo_text_path(cr, "345");
    cairo_fill(cr);
    cairo_show_page(cr);
    cairo_surface_finish(pdf.get());
    ASSERT_EQ(cairo_surface_status(pdf.get()), CAIRO_STATUS_SUCCESS);
    EXPECT_EQ(capture_json("broken.pdf"), Json::parse(R"([{"page":1,"table":[["0012","345"]]}])"));
}

TEST(ProcessPdf, BlankPdfProducesEmptyArrayWithoutOutputDirectory) {
    test_support::WorkingDirectory directory;
    ASSERT_NO_FATAL_FAILURE(fixture("blank.pdf", false));
    EXPECT_EQ(capture_json("blank.pdf"), Json::array());
    EXPECT_FALSE(fs::exists("output"));
}

TEST(ProcessPdf, RejectsInvalidWorkerCounts) {
    test_support::WorkingDirectory directory;
    ASSERT_NO_FATAL_FAILURE(fixture("blank.pdf", false));
    for (size_t workers : {0, 33}) {
        SCOPED_TRACE(workers);
        std::ostringstream out;
        EXPECT_THROW(write_result(out, process_pdf("blank.pdf", workers)), std::exception);
        EXPECT_TRUE(out.str().empty());
    }
}

TEST(ProcessPdf, RejectsInvalidPdfWithoutCreatingOutputDirectory) {
    test_support::WorkingDirectory directory;
    std::ofstream("invalid.pdf") << "not a PDF";
    std::ostringstream out;
    EXPECT_THROW(write_result(out, process_pdf("invalid.pdf", 2)), std::exception);
    EXPECT_TRUE(out.str().empty());
    EXPECT_FALSE(fs::exists("output"));
}
} // namespace

TEST(ProcessPdf, MergedHeaderAndVerticalSpanStayRagged) {
    test_support::WorkingDirectory directory;
    parsing::pdf::Surface surface(cairo_pdf_surface_create("merged.pdf", 600, 400),
                                  cairo_surface_destroy);
    parsing::pdf::Context context(cairo_create(surface.get()), cairo_destroy);
    auto* cr = context.get();
    cairo_set_line_width(cr, 1);
    cairo_rectangle(cr, 20, 20, 260, 160);
    cairo_move_to(cr, 20, 70);
    cairo_line_to(cr, 280, 70);
    cairo_move_to(cr, 90, 70);
    cairo_line_to(cr, 90, 180);
    cairo_move_to(cr, 90, 120);
    cairo_line_to(cr, 280, 120);
    cairo_stroke(cr);
    cairo_set_font_size(cr, 14);
    cairo_move_to(cr, 35, 100);
    cairo_show_text(cr, "001");
    cairo_move_to(cr, 110, 100);
    cairo_show_text(cr, "A");
    cairo_move_to(cr, 110, 150);
    cairo_show_text(cr, "B");
    cairo_show_page(cr);
    cairo_surface_finish(surface.get());
    parsing::pdf::check_cairo(cairo_surface_status(surface.get()));
    const auto expected = Json::parse(R"([{"page":1,"table":[[""],["001","A"],["B"]]}])");
    EXPECT_EQ(capture_json("merged.pdf"), expected);
}

TEST(ProcessPdf, ExtractsTiltedRasterGridBesideUnrelatedDiagonal) {
    test_support::WorkingDirectory directory;
    parsing::pdf::Surface surface(cairo_pdf_surface_create("skew.pdf", 360, 288),
                                  cairo_surface_destroy);
    parsing::pdf::Context context(cairo_create(surface.get()), cairo_destroy);
    cv::Mat image(1200, 1500, CV_8U, cv::Scalar(255));
    for (int y : {300, 600, 900}) cv::line(image, {210, y}, {1290, y}, 0, 4);
    for (int x : {210, 750, 1290}) cv::line(image, {x, 300}, {x, 900}, 0, 4);
    for (int i = 0; i < 4; ++i)
        cv::putText(image, std::to_string(123 + i), {350 + i % 2 * 540, 470 + i / 2 * 300},
                    cv::FONT_HERSHEY_SIMPLEX, 2.4, 0, 5, cv::LINE_AA);
    cv::warpAffine(image, image, cv::getRotationMatrix2D({750, 600}, 2, 1), image.size(),
                   cv::INTER_CUBIC, cv::BORDER_CONSTANT, 255);
    cv::line(image, {50, 40}, {1440, 190}, 0, 4);
    parsing::pdf::append_page(surface.get(), context.get(), image, 360, 288);
    cairo_surface_finish(surface.get());
    parsing::pdf::check_cairo(cairo_surface_status(surface.get()));
    EXPECT_EQ(capture_json("skew.pdf"),
              Json::parse(R"([{"page":1,"table":[["123","124"],["125","126"]]}])"));
}

TEST(ProcessPdf, ReusesWorkersWithoutRecognizingNativeOrRejectedPages) {
    test_support::WorkingDirectory directory;
    ASSERT_NO_FATAL_FAILURE(fixture("native.pdf", true));
    for (size_t workers : {1, 2, 4}) {
        SCOPED_TRACE(workers);
        std::vector<PageMetrics> pages;
        const auto result = measure_pdf("native.pdf", workers, pages);
        ASSERT_EQ(pages.size(), 3u);
        EXPECT_EQ(pages[0].native_cells, 1u);
        EXPECT_EQ(pages[2].native_cells, 1u);
        for (const auto& page : pages) EXPECT_EQ(page.ocr_calls, 0u);
        std::ostringstream out;
        write_result(out, result);
        EXPECT_EQ(Json::parse(out.str()),
                  Json::parse(R"([{"page":1,"table":[["FIRST"]]},{"page":2,"table":[["LAST"]]}])"));
        EXPECT_FALSE(fs::exists("output"));
    }
}
