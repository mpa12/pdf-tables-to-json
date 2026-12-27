#include "pipeline/pdf_extract_tables.h"
#include "pipeline/page_processing.h"
#include "pipeline/grid_selection.h"
#include "ocr/cell_recognition.h"
#include "pdf/raster_writer.h"
#include "support/pdf_fixture.h"
#include "support/working_directory.h"
#include <gtest/gtest.h>
#include <opencv2/imgproc.hpp>
#include <sstream>

namespace {
using namespace parsing::process_pdf;
using parsing::pdf::Context;
using parsing::pdf::Surface;

std::string serialize(const ProcessingResult& result) {
    std::ostringstream out;
    write_result(out, result);
    return out.str();
}

void append_nonexporting_pages(cairo_t* cr) {
    cairo_set_line_width(cr, 1);
    cairo_select_font_face(cr, "DejaVu Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(cr, 18);
    // A sheared frame passes selection but cannot yield axis-aligned cells.
    cairo_save(cr);
    const cairo_matrix_t shear{1, 0, 0.1, 1, 0, 0};
    cairo_transform(cr, &shear);
    cairo_rectangle(cr, 24, 20, 300, 180);
    cairo_stroke(cr);
    cairo_move_to(cr, 60, 70);
    cairo_show_text(cr, "IGNORED");
    cairo_restore(cr);
    cairo_show_page(cr);
    cairo_show_page(cr); // Rejected blank page.
}

TEST(PageProcessing, RetainedFrameAndRejectedPageProduceAnEmptyArrayInBothModes) {
    test_support::WorkingDirectory directory;
    Surface surface(cairo_pdf_surface_create("empty.pdf", 360, 240), cairo_surface_destroy);
    Context context(cairo_create(surface.get()), cairo_destroy);
    append_nonexporting_pages(context.get());
    cairo_surface_finish(surface.get());
    parsing::pdf::check_cairo(cairo_surface_status(surface.get()));
    for (size_t workers : {1, 2, 4}) {
        SCOPED_TRACE(workers);
        std::vector<PageMetrics> pages;
        const auto measured = measure_pdf("empty.pdf", workers, pages);
        ASSERT_EQ(measured.size(), 2u);
        EXPECT_TRUE(measured[0].kept);
        EXPECT_FALSE(measured[1].kept);
        for (const auto& page : pages) {
            EXPECT_TRUE(page.coverage.empty());
            EXPECT_EQ(page.detected_cells, 0u);
            EXPECT_EQ(page.skipped_empty, 0u);
            EXPECT_EQ(page.ocr_calls, 0u);
        }
        EXPECT_EQ(serialize(measured), "[]\n");
        EXPECT_EQ(serialize(process_pdf("empty.pdf", workers)), "[]\n");
        EXPECT_EQ(serialize(process_pdf("empty.pdf", workers, TextMode::native)), "[]\n");
    }
    const auto invalid = static_cast<TextMode>(-1);
    std::vector<PageMetrics> pages;
    EXPECT_THROW((void)process_pdf("empty.pdf", 1, invalid), std::invalid_argument);
    EXPECT_THROW((void)measure_pdf("empty.pdf", 1, pages, invalid), std::invalid_argument);
}

TEST(PageProcessing, OneNumberIsEnoughForPageAndTableEvidence) {
    test_support::WorkingDirectory directory;
    Surface surface(cairo_pdf_surface_create("number.pdf", 360, 240), cairo_surface_destroy);
    Context context(cairo_create(surface.get()), cairo_destroy);
    auto* cr = context.get();
    cairo_rectangle(cr, 20, 40, 320, 100);
    cairo_move_to(cr, 180, 40);
    cairo_line_to(cr, 180, 140);
    cairo_stroke(cr);
    cairo_select_font_face(cr, "DejaVu Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(cr, 18);
    cairo_move_to(cr, 45, 98);
    cairo_show_text(cr, "7");
    cairo_show_page(cr);
    cairo_surface_finish(surface.get());
    parsing::pdf::check_cairo(cairo_surface_status(surface.get()));
    for (const auto mode : {TextMode::automatic, TextMode::native}) {
        std::vector<PageMetrics> pages;
        const auto result = measure_pdf("number.pdf", 1, pages, mode);
        EXPECT_EQ(serialize(result),
                  "[\n  {\"page\": 1, \"table\": [\n    [\"7\", \"\"]\n  ]}\n]\n");
        ASSERT_EQ(pages.size(), 1u);
        ASSERT_TRUE(pages[0].text_layer);
        const auto& layer = *pages[0].text_layer;
        EXPECT_EQ(layer.page.quality(), WordQuality::potentially_usable);
        EXPECT_EQ(layer.assigned.quality(), WordQuality::potentially_usable);
        EXPECT_EQ(layer.assigned.usable, 1u);
        EXPECT_EQ(pages[0].ocr_calls, 0u);
    }
}

TEST(PageProcessing, NativeAlignsWordsAndPreservesUnverifiedText) {
    test_support::WorkingDirectory directory;
    Surface surface(cairo_pdf_surface_create("rotated.pdf", 360, 240), cairo_surface_destroy);
    Context context(cairo_create(surface.get()), cairo_destroy);
    auto* cr = context.get();
    append_nonexporting_pages(cr);
    cairo_rotate(cr, 3 * CV_PI / 180);
    cairo_rectangle(cr, 24, 20, 300, 180);
    cairo_move_to(cr, 24, 110);
    cairo_line_to(cr, 324, 110);
    cairo_stroke(cr);
    // Without deskewing the box, this word near the left edge maps to row one.
    cairo_set_font_size(cr, 10);
    cairo_move_to(cr, 28, 121);
    cairo_show_text(cr, "B");
    // Do not discard a word merely because it has no visible ink or contains U+FFFD.
    cairo_set_source_rgb(cr, 1, 1, 1);
    cairo_move_to(cr, 46, 65);
    cairo_show_text(cr, "A\xef\xbf\xbd");
    cairo_show_page(cr);
    cairo_surface_finish(surface.get());
    parsing::pdf::check_cairo(cairo_surface_status(surface.get()));

    std::vector<PageMetrics> pages;
    const auto result = measure_pdf("rotated.pdf", 2, pages, TextMode::native);
    EXPECT_EQ(serialize(result),
              "[\n  {\"page\": 2, \"table\": [\n    [\"A\xef\xbf\xbd\"],\n    [\"B\"]\n  ]}\n]\n");
    ASSERT_EQ(pages.size(), 3u);
    EXPECT_EQ(pages[2].native_cells, 2u);
    EXPECT_EQ(pages[2].replacement_cells, 1u);
    EXPECT_FALSE(pages[0].text_layer);
    EXPECT_FALSE(pages[1].text_layer);
    ASSERT_TRUE(pages[2].text_layer);
    const auto& layer = *pages[2].text_layer;
    EXPECT_EQ(layer.page.quality(), WordQuality::suspicious);
    EXPECT_EQ(layer.assigned.quality(), WordQuality::suspicious);
    EXPECT_EQ(layer.assigned.replacement, 1u);
    EXPECT_EQ(layer.assigned.usable, 1u);
    EXPECT_EQ(pages[2].ocr_calls, 0u);
    EXPECT_EQ(pages[2].ocr_retries, 0u);
}

TEST(PageProcessing, PreservesRotatedNativeBoxesAndMixedPageOrderAcrossModesAndWorkers) {
    test_support::WorkingDirectory directory;
    Surface surface(cairo_pdf_surface_create("pages.pdf", 360, 240), cairo_surface_destroy);
    Context context(cairo_create(surface.get()), cairo_destroy);
    auto* cr = context.get();
    append_nonexporting_pages(cr);

    // Without transforming the native boxes along with the grid, ink near the far
    // edge misses its box and forces OCR instead of preserving the native label.
    cairo_save(cr);
    cairo_rotate(cr, 3 * CV_PI / 180);
    cairo_rectangle(cr, 24, 20, 300, 180);
    cairo_move_to(cr, 174, 20);
    cairo_line_to(cr, 174, 200);
    cairo_move_to(cr, 24, 110);
    cairo_line_to(cr, 324, 110);
    cairo_stroke(cr);
    cairo_move_to(cr, 46, 65);
    cairo_show_text(cr, "0012");
    cairo_move_to(cr, 247, 175);
    cairo_show_text(cr, "O0");
    cairo_restore(cr);
    cairo_show_page(cr);

    cairo_rectangle(cr, 20, 40, 320, 100);
    cairo_move_to(cr, 180, 40);
    cairo_line_to(cr, 180, 140);
    cairo_stroke(cr);
    cairo_move_to(cr, 45, 98);
    cairo_show_text(cr, "Item");
    cairo_set_font_size(cr, 22);
    cairo_move_to(cr, 210, 98);
    cairo_text_path(cr, "12345");
    cairo_fill(cr);
    cairo_show_page(cr);

    // A single raster with no PDF words. Both copies must survive, with an
    // empty cell between them and no duplicate from the previous OCR page.
    cv::Mat scan(1000, 1500, CV_8U, cv::Scalar(255));
    cv::rectangle(scan, {75, 250}, {1425, 750}, 0, 4);
    for (int x : {525, 975}) cv::line(scan, {x, 250}, {x, 750}, 0, 4);
    for (int x : {180, 1080})
        cv::putText(scan, "67890", {x, 525}, cv::FONT_HERSHEY_SIMPLEX, 2, 0, 3, cv::LINE_AA);
    parsing::pdf::append_page(surface.get(), cr, scan, 360, 240);
    cairo_surface_finish(surface.get());
    parsing::pdf::check_cairo(cairo_surface_status(surface.get()));

    // The sheared frame consumes retained index 1. The blank page does not.
    constexpr auto expected = R"([
  {"page": 2, "table": [
    ["0012", ""],
    ["", "O0"]
  ]},
  {"page": 3, "table": [
    ["Item", "12345"]
  ]},
  {"page": 4, "table": [
    ["67890", "", "67890"]
  ]}
]
)";
    for (size_t workers : {1, 2, 4}) {
        SCOPED_TRACE(workers);
        const auto plain = process_pdf("pages.pdf", workers);
        std::vector<PageMetrics> pages;
        const auto measured = measure_pdf("pages.pdf", workers, pages);
        ASSERT_EQ(pages.size(), 5u);
        for (const auto* result : {&plain, &measured}) {
            ASSERT_EQ(result->size(), 5u);
            EXPECT_TRUE(result->at(0).kept);
            EXPECT_TRUE(result->at(0).tables.empty());
            EXPECT_EQ(result->at(0).stats.omitted_words, 0u);
            EXPECT_FALSE(result->at(1).kept);
            EXPECT_EQ(serialize(*result), expected);
        }
        EXPECT_EQ(pages[0].ocr_calls, 0u);
        EXPECT_EQ(pages[2].native_cells, 2u);
        EXPECT_EQ(pages[2].ocr_calls, 0u);
        EXPECT_EQ(pages[3].native_cells, 1u);
        EXPECT_GT(pages[3].ocr_calls, 0u);
        EXPECT_EQ(pages[4].native_cells, 0u);
        EXPECT_EQ(pages[4].ocr_calls - pages[4].ocr_retries, 2u);
        EXPECT_EQ(pages[4].skipped_empty, 1u);
    }
}

TEST(PageProcessing, LightGridAndFallbackPreserveRowsAndRetainedNumbersWithAnObserver) {
    using namespace parsing;
    test_support::WorkingDirectory directory;
    Surface surface(cairo_pdf_surface_create("paths.pdf", 360, 240), cairo_surface_destroy);
    Context context(cairo_create(surface.get()), cairo_destroy);
    auto* cr = context.get();
    append_nonexporting_pages(cr);
    // Leave room for the line detector's page-relative length cutoff above glyph height.
    cairo_pdf_surface_set_size(surface.get(), 480, 540);
    for (double shade : {0., 0.82}) {
        cairo_set_source_rgb(cr, shade, shade, shade);
        cairo_rectangle(cr, 20, 40, 320, 100);
        cairo_move_to(cr, 180, 40);
        cairo_line_to(cr, 180, 140);
        cairo_stroke(cr);
        cairo_set_source_rgb(cr, 0, 0, 0);
        cairo_set_font_size(cr, 10);
        cairo_move_to(cr, 45, 98);
        cairo_show_text(cr, "0012");
        cairo_show_page(cr);
    }
    cairo_surface_finish(surface.get());
    pdf::check_cairo(cairo_surface_status(surface.get()));
    constexpr auto expected = R"([
  {"page": 2, "table": [
    ["0012", ""]
  ]},
  {"page": 3, "table": [
    ["0012", ""]
  ]}
]
)";
    struct Observer final : debug::PageObserver {
        int selections = 0;
        void grid_selected(int index, const cv::Mat& gray, const debug::GridTrace& trace,
                           const detail::GridSelection& selection) override {
            EXPECT_EQ(index, selections++);
            EXPECT_EQ(selection.decision.lightweight, index == 2);
            if (index == 2) {
                EXPECT_EQ(trace.aligned.data, gray.data);
                EXPECT_EQ(trace.fixed.binary.data, selection.binary.data);
                EXPECT_FALSE(trace.adaptive);
                EXPECT_EQ(std::count(trace.fixed.confidence.begin(), trace.fixed.confidence.end(),
                                     tables_to_json::Confidence::strong),
                          1);
            }
            if (index == 3) {
                ASSERT_TRUE(trace.adaptive);
                EXPECT_TRUE(selection.adaptive);
                EXPECT_EQ(trace.adaptive->deskew.data, selection.binary.data);
            }
        }
        void borders_ready(const cv::Mat&, const cv::Mat&) override {}
        void cells_read(const cv::Mat&, const tables_to_json::Grid&,
                        const debug::CellTraces&) override {}
    };
    for (auto mode : {TextMode::automatic, TextMode::native}) {
        EXPECT_EQ(serialize(process_pdf::process_pdf("paths.pdf", 2, mode)), expected);
        detail::DocumentReader reader("paths.pdf");
        text_layer_pdf::WorkerOcr worker;
        Observer observer;
        ProcessingResult observed, control;
        for (int i = 0; i < reader.page_count(); ++i) {
            PageMetrics page;
            observed.push_back(detail::process_page(reader, i, worker, &page, &observer, mode,
                                                    detail::GridPolicy::try_light));
            control.push_back(detail::process_page(reader, i, worker, nullptr, nullptr, mode,
                                                   detail::GridPolicy::full));
            EXPECT_EQ(page.grid_decision.lightweight, i == 2) << page.grid_decision.fallback;
            EXPECT_EQ(page.grid_decision.fallback.empty(), i == 2);
            EXPECT_EQ(page.native_cells, i >= 2 ? 1u : 0u);
            EXPECT_EQ(page.ocr_calls, 0u);
            EXPECT_EQ(observed.back().kept, control.back().kept);
        }
        EXPECT_EQ(observer.selections, 4);
        EXPECT_EQ(serialize(observed), expected);
        EXPECT_EQ(serialize(control), expected);
    }
}

TEST(PageProcessing, StrongFixedRowWinsTieAgainstTwoAdaptiveRows) {
    test_support::WorkingDirectory directory;
    Surface surface(cairo_pdf_surface_create("rows.pdf", 192, 115.2), cairo_surface_destroy);
    Context context(cairo_create(surface.get()), cairo_destroy);
    cv::Mat image(480, 800, CV_8U, cv::Scalar(255));
    for (int y : {50, 260}) {
        const int shade = y == 50 ? 0 : 205;
        cv::rectangle(image, {80, y}, {720, y + 160}, shade, 3);
        cv::line(image, {340, y}, {340, y + 160}, shade, 3);
    }
    parsing::pdf::append_page(surface.get(), context.get(), image, 192, 115.2);
    cairo_surface_finish(surface.get());
    parsing::pdf::check_cairo(cairo_surface_status(surface.get()));
    std::vector<PageMetrics> pages;
    const auto measured = measure_pdf("rows.pdf", 1, pages);
    EXPECT_EQ(serialize(measured), serialize(process_pdf("rows.pdf", 1)));
    ASSERT_EQ(pages.size(), 1u);
    EXPECT_FALSE(pages[0].adaptive);
    ASSERT_EQ(pages[0].components.size(), 1u);
    EXPECT_EQ(pages[0].components.front().confidence, parsing::tables_to_json::Confidence::strong);
    EXPECT_EQ(measured.at(0).tables, (std::vector<parsing::tables_to_json::Table>{{{"", ""}}}));
    EXPECT_EQ(pages[0].coverage.at(0).count(Coverage::confirmed_empty), 2u);
    EXPECT_EQ(pages[0].skipped_empty, 2u);
    EXPECT_EQ(pages[0].native_cells, 0u);
    EXPECT_EQ(pages[0].ocr_calls, 0u);
    EXPECT_EQ(pages[0].ocr_retries, 0u);
}

TEST(PageProcessing, PropagatesWorkerRenderFailureWithoutPublishingAPartialResult) {
    test_support::WorkingDirectory directory;
    ASSERT_NO_THROW(test_support::create_late_render_failure("failure.pdf"));
    for (size_t workers : {1, 2, 4}) {
        SCOPED_TRACE(workers);
        std::ostringstream out;
        std::vector<PageMetrics> pages;
        EXPECT_THROW(write_result(out, measure_pdf("failure.pdf", workers, pages)),
                     std::overflow_error);
        EXPECT_THROW(write_result(out, process_pdf("failure.pdf", workers)), std::overflow_error);
        EXPECT_TRUE(out.str().empty());
        ASSERT_EQ(pages.size(), 4u);
        if (workers == 1) {
            EXPECT_EQ(pages[0].skipped_empty, 1u);
            EXPECT_TRUE(pages[2].components.empty());
            EXPECT_TRUE(pages[3].components.empty());
        }
    }
}
} // namespace
