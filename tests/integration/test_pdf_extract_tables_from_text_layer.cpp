#include "tables/pdf_extract_tables_from_text_layer.h"
#include "support/working_directory.h"
#include <cairo/cairo-pdf.h>
#include <gtest/gtest.h>
#include <fstream>
#include <iterator>
#include <memory>
#include <nlohmann/json.hpp>

using namespace parsing::tables_to_json;

namespace {
class TablesToJson : public testing::Test {
  protected:
    test_support::WorkingDirectory working_directory;

    void SetUp() override {
        std::unique_ptr<cairo_surface_t, decltype(&cairo_surface_destroy)> surface(
            cairo_pdf_surface_create("sample.pdf", 400, 400), cairo_surface_destroy);
        std::unique_ptr<cairo_t, decltype(&cairo_destroy)> context(cairo_create(surface.get()),
                                                                   cairo_destroy);
        cairo_select_font_face(context.get(), "DejaVu Sans", CAIRO_FONT_SLANT_NORMAL,
                               CAIRO_FONT_WEIGHT_NORMAL);
        cairo_set_font_size(context.get(), 12);
        for (int page = 0; page < 2; ++page) {
            cairo_set_line_width(context.get(), 0.6);
            for (double x : {10., 190., 350.}) {
                cairo_move_to(context.get(), x, 20);
                cairo_line_to(context.get(), x, 70);
            }
            for (double y : {20., 45., 70.}) {
                cairo_move_to(context.get(), 10, y);
                cairo_line_to(context.get(), 350, y);
            }
            cairo_stroke(context.get());
            cairo_move_to(context.get(), 20, 40);
            cairo_show_text(context.get(), "Item");
            cairo_move_to(context.get(), 200, 40);
            cairo_show_text(context.get(), "Price");
            cairo_move_to(context.get(), 20, 60);
            cairo_show_text(context.get(), "Apple");
            cairo_move_to(context.get(), 200, 60);
            cairo_show_text(context.get(), "10");
            cairo_show_page(context.get());
        }
        cairo_show_page(context.get());
        context.reset();
        cairo_surface_finish(surface.get());
        ASSERT_EQ(cairo_surface_status(surface.get()), CAIRO_STATUS_SUCCESS);
    }
};

TEST_F(TablesToJson, ExportsOrderedTablesAndSkipsBlankPage) {
    process_pdf("sample.pdf");
    std::ifstream input("output/json_docs/sample.json");
    ASSERT_TRUE(input.is_open());
    const auto json = nlohmann::json::parse(input);
    const Table expected_table = {{"Item", "Price"}, {"Apple", "10"}};
    EXPECT_EQ(json, nlohmann::json::array({{{"page", 1}, {"table", expected_table}},
                                           {{"page", 2}, {"table", expected_table}}}));
}

TEST_F(TablesToJson, RejectsOverwrite) {
    const fs::path output = "output/json_docs/sample.json";
    const std::string sentinel = "existing output must survive\n";
    fs::create_directories(output.parent_path());
    {
        std::ofstream file(output, std::ios::binary);
        file << sentinel;
        file.close();
        ASSERT_TRUE(file.good());
    }
    EXPECT_THROW(process_pdf("sample.pdf"), std::exception);
    std::ifstream file(output, std::ios::binary);
    ASSERT_TRUE(file.is_open());
    EXPECT_EQ(std::string(std::istreambuf_iterator<char>(file), {}), sentinel);
}

TEST_F(TablesToJson, RejectsAbsoluteInputWithoutOutput) {
    fs::copy_file("sample.pdf", "absolute-only.pdf");
    ASSERT_FALSE(fs::exists("output/json_docs/absolute-only.json"));
    EXPECT_THROW(process_pdf(fs::absolute("absolute-only.pdf")), std::exception);
    EXPECT_FALSE(fs::exists("output/json_docs/absolute-only.json"));
}

TEST_F(TablesToJson, RejectsMissingInput) {
    EXPECT_THROW(process_pdf("missing.pdf"), std::exception);
}
} // namespace
