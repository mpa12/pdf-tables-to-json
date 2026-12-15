#include "pipeline/process_pdf_debug.h"
#include "support/working_directory.h"
#include <gtest/gtest.h>
#include <cairo/cairo-pdf.h>
#include <fstream>
#include <memory>
#include <nlohmann/json.hpp>
#include <poppler-document.h>

using namespace parsing::process_pdf_debug;

namespace {
std::string read_bytes(const fs::path& path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error("Cannot read " + path.string());
    return std::string(std::istreambuf_iterator<char>(input), {});
}

void fixture(const fs::path& input, bool table) {
    const std::unique_ptr<cairo_surface_t, decltype(&cairo_surface_destroy)> pdf(
        cairo_pdf_surface_create(input.c_str(), table ? 600 : 144, table ? 400 : 144),
        cairo_surface_destroy);
    const std::unique_ptr<cairo_t, decltype(&cairo_destroy)> context(cairo_create(pdf.get()),
                                                                     cairo_destroy);
    cairo_set_source_rgb(context.get(), 1, 1, 1);
    cairo_paint(context.get());
    if (table) {
        cairo_set_source_rgb(context.get(), 0, 0, 0);
        cairo_select_font_face(context.get(), "DejaVu Sans", CAIRO_FONT_SLANT_NORMAL,
                               CAIRO_FONT_WEIGHT_NORMAL);
        cairo_set_font_size(context.get(), 16);
        cairo_move_to(context.get(), 150, 210);
        cairo_show_text(context.get(), "FIRST");
        cairo_set_line_width(context.get(), 1);
        cairo_rectangle(context.get(), 50, 50, 500, 300);
        cairo_stroke(context.get());
    }
    cairo_show_page(context.get());
    ASSERT_EQ(cairo_status(context.get()), CAIRO_STATUS_SUCCESS);
    cairo_surface_finish(pdf.get());
    ASSERT_EQ(cairo_surface_status(pdf.get()), CAIRO_STATUS_SUCCESS) << "Cannot write fixture";
}

TEST(ProcessPdfDebug, PublishesStagesPreflightsConflictsAndRegeneratesTable) {
    test_support::WorkingDirectory directory;
    const fs::path input = "scan with spaces;test.pdf";
    ASSERT_NO_FATAL_FAILURE(fixture(input, true));
    process_pdf_debug(input, PARSING_TEST_BINARY_DIR);
    for (const auto* folder : {"output/contrast_docs", "output/denoise_docs", "output/rotated_docs",
                               "output/detect_tables_docs", "output/text_layer_docs"}) {
        SCOPED_TRACE(folder);
        std::unique_ptr<poppler::document> document(
            poppler::document::load_from_file((fs::path(folder) / input).string()));
        ASSERT_NE(document, nullptr);
        EXPECT_EQ(document->pages(), 1);
    }
    for (const auto* folder : {"contrast_docs", "denoise_docs", "rotated_docs",
                               "detect_tables_docs", "text_layer_docs", "json_docs"}) {
        EXPECT_FALSE(fs::exists(folder)) << folder;
    }
    fs::path json_name = input;
    json_name.replace_extension(".json");
    const auto expected = nlohmann::json::parse(R"([{"page": 1, "table": [["FIRST"]]}])");
    EXPECT_EQ(nlohmann::json::parse(read_bytes(fs::path("output/json_docs") / json_name)),
              expected);
    for (const auto* folder : {"output/contrast_docs", "output/denoise_docs", "output/rotated_docs",
                               "output/detect_tables_docs", "output/text_layer_docs"})
        ASSERT_TRUE(fs::remove(fs::path(folder) / input));
    EXPECT_THROW(process_pdf_debug(input, PARSING_TEST_BINARY_DIR), std::exception);
    EXPECT_FALSE(fs::exists(fs::path("output/contrast_docs") / input))
        << "All output conflicts must be checked before the first stage";
    ASSERT_TRUE(fs::remove(fs::path("output/json_docs") / json_name));
    process_pdf_debug(input, PARSING_TEST_BINARY_DIR);
    EXPECT_EQ(nlohmann::json::parse(read_bytes(fs::path("output/json_docs") / json_name)),
              expected);
}

TEST(ProcessPdfDebug, FailedStageRaisesError) {
    test_support::WorkingDirectory directory;
    EXPECT_THROW(run_stage("/bin/false", "scan with spaces;test.pdf"), std::exception);
}

TEST(ProcessPdfDebug, NoTablesSkipsDownstreamStages) {
    test_support::WorkingDirectory directory;
    const fs::path blank = "blank.pdf";
    ASSERT_NO_FATAL_FAILURE(fixture(blank, false));
    process_pdf_debug(blank, PARSING_TEST_BINARY_DIR);
    EXPECT_TRUE(fs::is_regular_file(fs::path("output/rotated_docs") / blank));
    EXPECT_FALSE(fs::exists(fs::path("output/detect_tables_docs") / blank));
    EXPECT_FALSE(fs::exists(fs::path("output/text_layer_docs") / blank));
    EXPECT_FALSE(fs::exists("output/json_docs/blank.json"));
}
} // namespace
