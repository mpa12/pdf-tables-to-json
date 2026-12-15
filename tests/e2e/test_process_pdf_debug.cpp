#include "pipeline/process_pdf_debug.h"
using namespace parsing::process_pdf_debug;
#include <cairo/cairo-pdf.h>
#include <cstdlib>
#include <fstream>
#include <nlohmann/json.hpp>
#include <poppler-document.h>
#include "support/working_directory.h"

std::string read_bytes(const fs::path& path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error("Cannot read " + path.string());
    return std::string(std::istreambuf_iterator<char>(input), {});
}

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

int main() {
    try {
        test_support::WorkingDirectory directory;
        const fs::path input = "scan with spaces;test.pdf";
        auto* pdf = cairo_pdf_surface_create(input.c_str(), 600, 400);
        auto* context = cairo_create(pdf);
        cairo_set_source_rgb(context, 1, 1, 1);
        cairo_paint(context);
        cairo_set_source_rgb(context, 0, 0, 0);
        cairo_select_font_face(context, "DejaVu Sans", CAIRO_FONT_SLANT_NORMAL,
                               CAIRO_FONT_WEIGHT_NORMAL);
        cairo_set_font_size(context, 16);
        cairo_move_to(context, 150, 210);
        cairo_show_text(context, "FIRST");
        cairo_set_line_width(context, 1);
        cairo_rectangle(context, 50, 50, 500, 300);
        cairo_stroke(context);
        cairo_show_page(context);
        cairo_destroy(context);
        cairo_surface_finish(pdf);
        require(cairo_surface_status(pdf) == CAIRO_STATUS_SUCCESS, "Cannot write fixture");
        cairo_surface_destroy(pdf);
        process_pdf_debug(input, fs::canonical("/proc/self/exe").parent_path());
        for (const auto* folder :
             {"output/contrast_docs", "output/denoise_docs", "output/rotated_docs",
              "output/detect_tables_docs", "output/text_layer_docs"}) {
            std::unique_ptr<poppler::document> document(
                poppler::document::load_from_file((fs::path(folder) / input).string()));
            require(document && document->pages() == 1,
                    "Stage output must be a readable one-page PDF");
        }
        for (const auto* folder : {"contrast_docs", "denoise_docs", "rotated_docs",
                                   "detect_tables_docs", "text_layer_docs", "json_docs", "codes"}) {
            require(!fs::exists(folder),
                    "Output directories must not be created in the working directory root");
        }
        fs::path json_name = input;
        json_name.replace_extension(".json");
        const auto expected = nlohmann::json::parse(R"([{"page": 1, "table": [["FIRST"]]}])");
        require(nlohmann::json::parse(read_bytes(fs::path("output/json_docs") / json_name)) ==
                    expected,
                "Pipeline must extract the fixture table");
        require(!fs::exists("output/codes"), "Codes output created");
        fs::create_directories("output/codes");
        fs::copy_file(fs::path("output/json_docs") / json_name,
                      fs::path("output/codes") / json_name);
        const auto codes_bytes = read_bytes(fs::path("output/codes") / json_name);
        for (const auto* folder :
             {"output/contrast_docs", "output/denoise_docs", "output/rotated_docs",
              "output/detect_tables_docs", "output/text_layer_docs"})
            fs::remove(fs::path(folder) / input);
        bool refused = false;
        try {
            process_pdf_debug(input, fs::canonical("/proc/self/exe").parent_path());
        } catch (const std::exception&) {
            refused = true;
        }
        require(refused && !fs::exists(fs::path("output/contrast_docs") / input),
                "All output conflicts must be checked before the first stage");
        fs::remove(fs::path("output/json_docs") / json_name);
        process_pdf_debug(input, fs::canonical("/proc/self/exe").parent_path());
        require(nlohmann::json::parse(read_bytes(fs::path("output/json_docs") / json_name)) ==
                    expected,
                "Existing codes blocked processing");
        require(read_bytes(fs::path("output/codes") / json_name) == codes_bytes,
                "Existing codes were modified");
        refused = false;
        try {
            run_stage("/bin/false", input);
        } catch (const std::exception&) {
            refused = true;
        }
        require(refused, "Failed stage must raise an error");
        const fs::path blank = "blank.pdf";
        pdf = cairo_pdf_surface_create(blank.c_str(), 144, 144);
        context = cairo_create(pdf);
        cairo_set_source_rgb(context, 1, 1, 1);
        cairo_paint(context);
        cairo_show_page(context);
        cairo_destroy(context);
        cairo_surface_finish(pdf);
        require(cairo_surface_status(pdf) == CAIRO_STATUS_SUCCESS, "Cannot write blank fixture");
        cairo_surface_destroy(pdf);
        process_pdf_debug(blank, fs::canonical("/proc/self/exe").parent_path());
        require(fs::is_regular_file(fs::path("output/rotated_docs") / blank),
                "Blank pipeline stopped too early");
        require(!fs::exists(fs::path("output/detect_tables_docs") / blank) &&
                    !fs::exists(fs::path("output/text_layer_docs") / blank) &&
                    !fs::exists("output/json_docs/blank.json") &&
                    !fs::exists("output/codes/blank.json"),
                "No-tables pipeline must skip downstream stages");
        std::cout << "All pipeline tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Test failed: " << error.what() << '\n';
        return 1;
    }
}
