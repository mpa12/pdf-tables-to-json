#include "ocr/text_layer_pdf.h"
#include "support/working_directory.h"
#include <cairo/cairo-pdf.h>
#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <fstream>
#include <iterator>
#include <memory>

using namespace parsing::text_layer_pdf;

namespace {
using SurfaceOwner = std::unique_ptr<cairo_surface_t, decltype(&cairo_surface_destroy)>;
using ContextOwner = std::unique_ptr<cairo_t, decltype(&cairo_destroy)>;

class TextLayerMerge : public testing::Test {
  protected:
    test_support::WorkingDirectory working_directory;
    const fs::path directory = fs::current_path();

    void create_regions(size_t layer_count) {
        SurfaceOwner layers(cairo_pdf_surface_create("dense-regions.pdf", 600, 900),
                            cairo_surface_destroy);
        ContextOwner context(cairo_create(layers.get()), cairo_destroy);
        cairo_select_font_face(context.get(), "DejaVu Sans", CAIRO_FONT_SLANT_NORMAL,
                               CAIRO_FONT_WEIGHT_NORMAL);
        cairo_set_font_size(context.get(), 10);
        for (size_t i = 0; i < layer_count; ++i) {
            cairo_move_to(context.get(), 20 + (i % 5) * 110, 20 + (i / 5) * 14);
            const auto label = "LAYER" + std::to_string(1000 + i);
            cairo_show_text(context.get(), label.c_str());
            cairo_show_page(context.get());
        }
        context.reset();
        cairo_surface_finish(layers.get());
        ASSERT_EQ(cairo_surface_status(layers.get()), CAIRO_STATUS_SUCCESS);
    }
};

TEST_F(TextLayerMerge, PreservesAllDenseLayersAndCoordinates) {
    // Hundreds of overlays used to exceed readers' Form XObject nesting limit.
    constexpr size_t layer_count = 300;
    ASSERT_NO_FATAL_FAILURE(create_regions(layer_count));
    const auto merged = merge_regions("dense-regions.pdf", layer_count, directory, "dense");
    std::unique_ptr<poppler::document> dense(poppler::document::load_from_file(merged.string()));
    ASSERT_NE(dense, nullptr);
    ASSERT_EQ(dense->pages(), 1);
    std::unique_ptr<poppler::page> page(dense->create_page(0));
    ASSERT_NE(page, nullptr);
    const auto bytes = page->text().to_utf8();
    const std::string text(bytes.begin(), bytes.end());
    EXPECT_THAT(page->text_list(), testing::SizeIs(layer_count));
    for (size_t i = 0; i < layer_count; ++i) {
        const auto label = "LAYER" + std::to_string(1000 + i);
        ASSERT_THAT(text, testing::HasSubstr(label));
        EXPECT_EQ(text.find(label, text.find(label) + 1), std::string::npos)
            << "Dense merge duplicated " << label;
    }
    for (const auto& word : page->text_list()) {
        const auto word_bytes = word.text().to_utf8();
        const size_t i =
            std::stoul(std::string(word_bytes.begin(), word_bytes.end()).substr(5)) - 1000;
        const auto box = word.bbox();
        const double x = 20 + (i % 5) * 110, baseline = 20 + (i / 5) * 14;
        EXPECT_LT(std::abs(box.left() - x), 2);
        EXPECT_GT(box.top(), baseline - 14);
        EXPECT_LT(box.bottom(), baseline + 4);
    }
    EXPECT_EQ(page->page_rect().width(), 600);
    EXPECT_EQ(page->page_rect().height(), 900);
}

TEST_F(TextLayerMerge, RejectsEmptyMerge) {
    // Zero regions are rejected before the input is opened; no PDF fixture is needed.
    EXPECT_THAT([&] { merge_regions("missing-regions.pdf", 0, directory, "empty"); },
                testing::ThrowsMessage<std::runtime_error>(
                    testing::StrEq("No region pages to merge.")));
    EXPECT_TRUE(fs::is_empty(directory));
}

TEST_F(TextLayerMerge, MergesSingleAndOddLayerCounts) {
    ASSERT_NO_FATAL_FAILURE(create_regions(3));
    for (size_t count : {size_t(1), size_t(3)}) {
        SCOPED_TRACE(count);
        const auto path =
            merge_regions("dense-regions.pdf", count, directory, "small-" + std::to_string(count));
        std::unique_ptr<poppler::document> small(poppler::document::load_from_file(path.string()));
        ASSERT_NE(small, nullptr);
        std::unique_ptr<poppler::page> page(small->create_page(0));
        ASSERT_NE(page, nullptr);
        EXPECT_THAT(page->text_list(), testing::SizeIs(count));
    }
}

class TextLayerPdf : public testing::Test {
  protected:
    test_support::WorkingDirectory working_directory;

    void SetUp() override {
        SurfaceOwner raster(cairo_image_surface_create(CAIRO_FORMAT_RGB24, 1200, 900),
                            cairo_surface_destroy);
        ContextOwner context(cairo_create(raster.get()), cairo_destroy);
        auto* cr = context.get();
        cairo_set_source_rgb(cr, 1, 1, 1);
        cairo_paint(cr);
        cairo_set_source_rgb(cr, 0, 0, 0);
        cairo_set_line_width(cr, 3);
        for (int y : {200, 400, 600}) {
            cairo_move_to(cr, 100, y);
            cairo_line_to(cr, 1100, y);
        }
        for (int x : {100, 1100}) {
            cairo_move_to(cr, x, 200);
            cairo_line_to(cr, x, 600);
        }
        cairo_move_to(cr, 600, 400);
        cairo_line_to(cr, 600, 600);
        cairo_stroke(cr);
        cairo_select_font_face(cr, "DejaVu Sans", CAIRO_FONT_SLANT_NORMAL,
                               CAIRO_FONT_WEIGHT_NORMAL);
        cairo_set_font_size(cr, 50);
        const auto text = [&](int x, int y, const char* value) {
            cairo_move_to(cr, x, y);
            cairo_show_text(cr, value);
        };
        text(100, 100, "OUTSIDE TITLE");
        text(150, 300, "MERGED HEADER");
        text(150, 520, "12345");
        text(650, 520, "67890");
        context.reset();
        SurfaceOwner pdf(cairo_pdf_surface_create("fixture.pdf", 288, 216), cairo_surface_destroy);
        ContextOwner pdf_context(cairo_create(pdf.get()), cairo_destroy);
        cr = pdf_context.get();
        cairo_scale(cr, 72.0 / dpi, 72.0 / dpi);
        cairo_set_source_surface(cr, raster.get(), 0, 0);
        cairo_paint(cr);
        cairo_show_page(cr);
        cairo_identity_matrix(cr);
        cairo_pdf_surface_set_size(pdf.get(), 144, 216);
        cairo_show_page(cr);
        pdf_context.reset();
        cairo_surface_finish(pdf.get());
        ASSERT_EQ(cairo_surface_status(pdf.get()), CAIRO_STATUS_SUCCESS);
    }
};

TEST_F(TextLayerPdf, PreservesAppearanceAndAddsAlignedText) {
    process_pdf("fixture.pdf", "eng");
    std::unique_ptr<poppler::document> source(poppler::document::load_from_file("fixture.pdf"));
    std::unique_ptr<poppler::document> result(
        poppler::document::load_from_file("output/text_layer_docs/fixture.pdf"));
    ASSERT_NE(source, nullptr);
    ASSERT_NE(result, nullptr);
    ASSERT_EQ(source->pages(), 2);
    ASSERT_EQ(result->pages(), 2);
    poppler::page_renderer renderer;
    renderer.set_image_format(poppler::image::format_rgb24);
    for (int i = 0; i < 2; ++i) {
        SCOPED_TRACE(i);
        std::unique_ptr<poppler::page> before(source->create_page(i)),
            after(result->create_page(i));
        ASSERT_NE(before, nullptr);
        ASSERT_NE(after, nullptr);
        auto a = renderer.render_page(before.get(), dpi, dpi);
        auto b = renderer.render_page(after.get(), dpi, dpi);
        ASSERT_TRUE(a.is_valid());
        ASSERT_TRUE(b.is_valid());
        ASSERT_EQ(a.width(), b.width());
        ASSERT_EQ(a.height(), b.height());
        for (int y = 0; y < a.height(); ++y) {
            EXPECT_TRUE(std::equal(a.const_data() + y * a.bytes_per_row(),
                                   a.const_data() + y * a.bytes_per_row() + a.width() * 3,
                                   b.const_data() + y * b.bytes_per_row()))
                << "Original appearance changed at row " << y;
        }
        const auto utf8 = after->text().to_utf8();
        const std::string content(utf8.begin(), utf8.end());
        SCOPED_TRACE(content);
        if (i == 0) {
            for (const auto* expected : {"OUTSIDE", "MERGED", "12345", "67890"}) {
                ASSERT_THAT(content, testing::HasSubstr(expected));
                EXPECT_EQ(content.find(expected, content.find(expected) + 1), std::string::npos)
                    << "OCR text duplicated: " << expected;
            }
            bool aligned = false;
            for (const auto& word : after->text_list()) {
                const auto bytes = word.text().to_utf8();
                if (std::string(bytes.begin(), bytes.end()) == "67890") {
                    const auto box = word.bbox();
                    aligned = box.left() > 150 && box.left() < 165 && box.top() > 110 &&
                              box.bottom() < 130;
                }
            }
            EXPECT_TRUE(aligned) << "Cell text coordinates shifted";
        } else {
            EXPECT_EQ(content.find_first_not_of(" \t\r\n\f"), std::string::npos);
        }
    }
}

TEST_F(TextLayerPdf, RejectsOverwrite) {
    const fs::path output = "output/text_layer_docs/fixture.pdf";
    const std::string sentinel = "existing output must survive\n";
    fs::create_directories(output.parent_path());
    {
        std::ofstream file(output, std::ios::binary);
        file << sentinel;
        file.close();
        ASSERT_TRUE(file.good());
    }
    EXPECT_THROW(process_pdf("fixture.pdf", "eng"), std::exception);
    std::ifstream file(output, std::ios::binary);
    ASSERT_TRUE(file.is_open());
    EXPECT_EQ(std::string(std::istreambuf_iterator<char>(file), {}), sentinel);
}
} // namespace
