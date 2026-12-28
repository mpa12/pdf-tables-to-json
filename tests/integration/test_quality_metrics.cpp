#include "pipeline/pdf_extract_tables.h"
#include "support/pdf_fixture.h"
#include "support/working_directory.h"
#include <gtest/gtest.h>
#include <sstream>

TEST(QualityMetrics, ResetsCountersAndMeasuresUnselectedPages) {
    using namespace parsing::process_pdf;
    test_support::WorkingDirectory directory;
    std::vector<PageMetrics> pages;
    test_support::create_pdf_fixture("table.pdf", true);
    auto measured = measure_pdf("table.pdf", 1, pages);
    ASSERT_EQ(pages.size(), 1u);
    EXPECT_EQ(pages.front().native_cells, 1u);
    EXPECT_EQ(pages.front().ocr_calls, 0u);
    std::ostringstream normal, diagnostic;
    write_result(normal, process_pdf("table.pdf", 1));
    write_result(diagnostic, measured);
    EXPECT_EQ(normal.str(), diagnostic.str());
    test_support::create_pdf_fixture("blank.pdf", false);
    EXPECT_FALSE(measure_pdf("blank.pdf", 2, pages).at(0).kept);
    ASSERT_EQ(pages.size(), 1u);
    EXPECT_GT(pages.front().milliseconds, 0);
    EXPECT_EQ(pages.front().native_cells, 0u);
    EXPECT_EQ(pages.front().ocr_calls, 0u);
    EXPECT_EQ(pages.front().skipped_empty, 0u);
}

TEST(QualityMetrics, ReusesNativeWordsNearDividerAfterDeskew) {
    using namespace parsing::process_pdf;
    test_support::WorkingDirectory directory;
    {
        const std::unique_ptr<cairo_surface_t, decltype(&cairo_surface_destroy)> pdf(
            cairo_pdf_surface_create("native.pdf", 360, 240), cairo_surface_destroy);
        const std::unique_ptr<cairo_t, decltype(&cairo_destroy)> context(cairo_create(pdf.get()),
                                                                         cairo_destroy);
        auto* cr = context.get();
        cairo_translate(cr, 180, 120);
        cairo_rotate(cr, 2 * CV_PI / 180);
        cairo_set_line_width(cr, 1);
        cairo_rectangle(cr, -140, -80, 280, 160);
        cairo_move_to(cr, 0, -80);
        cairo_line_to(cr, 0, 80);
        cairo_move_to(cr, -140, 0);
        cairo_line_to(cr, 140, 0);
        cairo_stroke(cr);
        cairo_set_font_size(cr, 16);
        cairo_move_to(cr, 5, -30);
        cairo_show_text(cr, "00123");
        cairo_move_to(cr, -120, 45);
        cairo_show_text(cr, "LEFT");
        cairo_show_page(cr);
        ASSERT_EQ(cairo_status(cr), CAIRO_STATUS_SUCCESS);
    }
    std::vector<PageMetrics> pages;
    const auto result = measure_pdf("native.pdf", 1, pages);
    ASSERT_EQ(pages.size(), 1u);
    EXPECT_EQ(pages[0].native_cells, 2u);
    EXPECT_EQ(pages[0].ocr_calls, 0u);
    ASSERT_EQ(result.at(0).tables.size(), 1u);
    EXPECT_EQ(result[0].tables[0], (parsing::tables_to_json::Table{{"", "00123"}, {"LEFT", ""}}));
}
