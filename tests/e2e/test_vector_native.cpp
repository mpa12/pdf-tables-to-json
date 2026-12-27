#include "support/vector_grid.h"
#include "support/working_directory.h"
#include "ocr/cell_recognition.h"
#include "pdf/raster_writer.h"
#include "pdf/render.h"
#include "pipeline/page_processing.h"
#include <gtest/gtest.h>
#include <sstream>

namespace {
using namespace parsing::process_pdf;
using namespace test_support::vector_grid;
using parsing::pdf::Context;
using parsing::pdf::Surface;
using parsing::tables_to_json::Table;

// Draw in a local top-left frame. The recording surface becomes a PDF Form XObject.
void draw(cairo_t* cr) {
    cairo_set_line_width(cr, 1);
    cairo_rectangle(cr, 0, 0, 200, 120);
    cairo_move_to(cr, 0, 60);
    cairo_line_to(cr, 200, 60);
    cairo_stroke(cr);
    cairo_rectangle(cr, 99.5, 60, 1, 60);
    cairo_fill(cr);
    cairo_select_font_face(cr, "DejaVu Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(cr, 18);
    cairo_move_to(cr, 65, 36);
    cairo_show_text(cr, "12345");
    cairo_move_to(cr, 18, 96);
    cairo_show_text(cr, "67890");
}

void fixture() {
    Surface pdf(cairo_pdf_surface_create("forms.pdf", 520, 240), cairo_surface_destroy);
    Context context(cairo_create(pdf.get()), cairo_destroy);
    auto* cr = context.get();
    Surface form(cairo_recording_surface_create(CAIRO_CONTENT_COLOR_ALPHA, nullptr),
                 cairo_surface_destroy);
    Context nested(cairo_create(form.get()), cairo_destroy);
    draw(nested.get());
    parsing::pdf::check_cairo(cairo_status(nested.get()));
    for (int i = 0; i < 3; ++i) {
        cairo_save(cr);
        if (i == 0) {
            cairo_rectangle(cr, 0, 0, 75, 240); // Only the left strip, no closed cells.
            cairo_clip(cr);
        }
        cairo_translate(cr, 20, 45);
        cairo_scale(cr, 1, 1.25);
        cairo_set_source_surface(cr, form.get(), 0, 0);
        cairo_paint(cr);
        cairo_restore(cr);
        if (i == 2) {
            Surface scan(cairo_image_surface_create(CAIRO_FORMAT_RGB24, 880, 560),
                         cairo_surface_destroy);
            Context raster(cairo_create(scan.get()), cairo_destroy);
            cairo_set_source_rgb(raster.get(), 1, 1, 1);
            cairo_paint(raster.get());
            cairo_set_source_rgb(raster.get(), 0, 0, 0);
            cairo_scale(raster.get(), 4, 4);
            cairo_translate(raster.get(), 10, 10);
            draw(raster.get());
            parsing::pdf::check_cairo(cairo_status(raster.get()));
            cairo_save(cr);
            cairo_translate(cr, 275, 48);
            cairo_scale(cr, 0.25, 0.25);
            cairo_set_source_surface(cr, scan.get(), 0, 0);
            cairo_paint(cr);
            cairo_restore(cr);
        }
        cairo_show_page(cr);
    }
    parsing::pdf::check_cairo(cairo_status(cr));
    cairo_surface_finish(pdf.get());
    parsing::pdf::check_cairo(cairo_surface_status(pdf.get()));
}

// This inventory is supplied by the test, NOT by Poppler. Its words come from the PDF.
Page inventory(int index) {
    Page page{{0, 0, 520, 240},
              0,
              {{Paint::stroke, {0, 0}, {200, 0}},
               {Paint::stroke, {0, 60}, {200, 60}},
               {Paint::stroke, {0, 120}, {200, 120}},
               {Paint::stroke, {0, 0}, {0, 120}},
               {Paint::stroke, {200, 0}, {200, 120}},
               {Paint::fill, {99.5, 60}, {100.5, 120}}}};
    for (auto& obj : page.objects) {
        obj.transform = {1, 0, 20, 0, -1.25, 195};
        if (index == 0) obj.paint = Paint::clipped;
    }
    if (index == 2) page.objects.push_back({Paint::image, {275, 52}, {495, 192}});
    return page;
}

enum class Geometry { raster, synthetic };
class VectorNative : public testing::Test {
  protected:
    test_support::WorkingDirectory directory;
    void SetUp() override { fixture(); }
    void run(Geometry geometry, TextMode mode) {
        detail::DocumentReader reader("forms.pdf");
        ASSERT_EQ(reader.page_count(), 3);
        parsing::text_layer_pdf::WorkerOcr worker;
        ProcessingResult result;
        for (int i = 0; i < reader.page_count(); ++i) {
            SCOPED_TRACE(i);
            auto grid = geometry == Geometry::synthetic && mode == TextMode::native
                            ? reconstruct(inventory(i))
                            : std::nullopt;
            const auto path = geometry == Geometry::raster ? "raster-reference"
                              : grid                       ? "direct-synthetic"
                                                           : "raster-fallback";
            RecordProperty("page" + std::to_string(i + 1), path);
            EXPECT_EQ(grid.has_value(),
                      geometry == Geometry::synthetic && mode == TextMode::native && i == 1);
            PageMetrics metrics;
            if (grid) {
                PageResult page;
                page.kept = true;
                assign_words(*grid, reader.words(i), &page.stats);
                page.tables = detail::export_cells(*grid);
                result.push_back(std::move(page));
            } else {
                result.push_back(detail::process_page(reader, i, worker, &metrics, nullptr, mode));
            }
            EXPECT_EQ(result.back().kept, i != 0);
            EXPECT_EQ(metrics.ocr_calls - metrics.ocr_retries,
                      mode == TextMode::automatic && i == 2 ? 2u : 0u);
            RecordProperty("ocr" + std::to_string(i + 1), std::to_string(metrics.ocr_calls));
        }
        const Table digital{{"12345"}, {"67890", ""}};
        const Table image = mode == TextMode::native ? Table{{""}, {"", ""}} : digital;
        EXPECT_TRUE(result[0].tables.empty());
        EXPECT_EQ(result[1].tables, (std::vector<Table>{digital}));
        EXPECT_EQ(result[2].tables, (std::vector<Table>{digital, image}));
        std::ostringstream actual, expected;
        write_result(actual, result);
        write_result(expected, {{true, {digital}, {}}, {true, {digital, image}, {}}});
        EXPECT_EQ(actual.str(), expected.str());
    }
};

TEST_F(VectorNative, PublicPageApiShowsTransformedInkButNoExtraWordsForTheScan) {
    const auto document = parsing::pdf::open_document("forms.pdf");
    const parsing::pdf::Renderer renderer;
    for (int i = 0; i < 3; ++i) {
        const auto page = parsing::pdf::load_page(*document, i);
        EXPECT_EQ(page->page_rect().width(), 520);
        EXPECT_EQ(page->page_rect().height(), 240);
        auto image = renderer.render(*page, 144, "Cannot render Form probe");
        const auto pixels = parsing::pdf::pixel_view(image);
        ASSERT_EQ(pixels.size(), cv::Size(1040, 480));
        const auto ink = [&](int x, int y) { return pixels.at<cv::Vec3b>(2 * y, 2 * x)[0] < 128; };
        EXPECT_TRUE(ink(45, 120));
        EXPECT_EQ(ink(180, 120), i != 0); // Stroked rule past the clip.
        EXPECT_EQ(ink(120, 140), i != 0); // Filled divider inside the form.
        EXPECT_EQ(ink(300, 118), i == 2); // Image-only rule.
        if (i != 0) {
            const auto words = parsing::tables_to_json::page_words(*page);
            ASSERT_EQ(words.size(), 2u);
            EXPECT_EQ(words.front().text, "12345");
            EXPECT_NEAR(words.front().left, 85, 1);
            EXPECT_EQ(words.back().text, "67890");
        }
    }
}

TEST_F(VectorNative, RasterReference) {
    run(Geometry::raster, TextMode::native);
}
TEST_F(VectorNative, SyntheticNative) {
    run(Geometry::synthetic, TextMode::native);
}
TEST_F(VectorNative, AutomaticRequiresRealInk) {
    run(Geometry::synthetic, TextMode::automatic);
}
} // namespace
