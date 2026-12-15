#include "tables/tables_to_json.h"
using namespace parsing::tables_to_json;
#include <cairo/cairo-pdf.h>
#include <nlohmann/json.hpp>

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

int main() {
    char directory[] = "/tmp/test_tables_to_json_XXXXXX";
    require(mkdtemp(directory) != nullptr, "Create test directory");
    const auto original = fs::current_path();
    fs::current_path(directory);
    try {
        cairo_surface_t* surface = cairo_pdf_surface_create("sample.pdf", 400, 400);
        cairo_t* context = cairo_create(surface);
        cairo_select_font_face(context, "DejaVu Sans", CAIRO_FONT_SLANT_NORMAL,
                               CAIRO_FONT_WEIGHT_NORMAL);
        cairo_set_font_size(context, 12);
        for (int page = 0; page < 2; ++page) {
            cairo_set_line_width(context, 0.6);
            for (double x : {10., 190., 350.}) {
                cairo_move_to(context, x, 20);
                cairo_line_to(context, x, 70);
            }
            for (double y : {20., 45., 70.}) {
                cairo_move_to(context, 10, y);
                cairo_line_to(context, 350, y);
            }
            cairo_stroke(context);
            cairo_move_to(context, 20, 40);
            cairo_show_text(context, "Item");
            cairo_move_to(context, 200, 40);
            cairo_show_text(context, "Price");
            cairo_move_to(context, 20, 60);
            cairo_show_text(context, "Apple");
            cairo_move_to(context, 200, 60);
            cairo_show_text(context, "10");
            cairo_show_page(context);
        }
        cairo_show_page(context);
        cairo_destroy(context);
        cairo_surface_finish(surface);
        require(cairo_surface_status(surface) == CAIRO_STATUS_SUCCESS, "Create fixture PDF");
        cairo_surface_destroy(surface);
        process_pdf("sample.pdf");
        std::ifstream input("output/json_docs/sample.json");
        require(input.is_open(), "Open exported JSON");
        const auto json = nlohmann::json::parse(input);
        const Table expected_table = {{"Item", "Price"}, {"Apple", "10"}};
        require(json == nlohmann::json::array({{{"page", 1}, {"table", expected_table}},
                                               {{"page", 2}, {"table", expected_table}}}),
                "Export complete ordered tables, number pages and skip the blank page");
        bool rejected = false;
        try {
            process_pdf("sample.pdf");
        } catch (const std::exception&) {
            rejected = true;
        }
        require(rejected, "Reject overwrite");
        fs::copy_file("sample.pdf", "absolute-only.pdf");
        require(!fs::exists("output/json_docs/absolute-only.json"),
                "Absolute-path rejection has no output conflict");
        rejected = false;
        try {
            process_pdf(fs::absolute("absolute-only.pdf"));
        } catch (const std::exception&) {
            rejected = true;
        }
        require(rejected, "Reject absolute path");
        require(!fs::exists("output/json_docs/absolute-only.json"),
                "Rejected absolute path creates no output");
        rejected = false;
        try {
            process_pdf("missing.pdf");
        } catch (const std::exception&) {
            rejected = true;
        }
        require(rejected, "Reject missing file");
        fs::current_path(original);
        fs::remove_all(directory);
    } catch (...) {
        fs::current_path(original);
        fs::remove_all(directory);
        throw;
    }
    std::cout << "tables_to_json tests passed\n";
}
