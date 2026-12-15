#include "pipeline/process_pdf_debug.h"
using namespace parsing::process_pdf_debug;
#include <cairo/cairo-pdf.h>
#include <cstdlib>

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

int main() {
    try {
        char pattern[] = "/tmp/process-pdf-test-XXXXXX";
        require(mkdtemp(pattern) != nullptr, "Cannot create test directory");
        const fs::path directory(pattern);
        const auto previous = fs::current_path();
        fs::current_path(directory);
        const fs::path input = "scan with spaces;test.pdf";
        auto* pdf = cairo_pdf_surface_create(input.c_str(), 288, 144);
        auto* context = cairo_create(pdf);
        cairo_set_source_rgb(context, 1, 1, 1);
        cairo_paint(context);
        cairo_set_source_rgb(context, 0, 0, 0);
        cairo_set_font_size(context, 20);
        cairo_move_to(context, 20, 70);
        cairo_show_text(context, "HELLO WORLD");
        cairo_set_line_width(context, 2);
        cairo_rectangle(context, 10, 20, 268, 100);
        cairo_stroke(context);
        cairo_show_page(context);
        cairo_destroy(context);
        cairo_surface_finish(pdf);
        require(cairo_surface_status(pdf) == CAIRO_STATUS_SUCCESS, "Cannot write fixture");
        cairo_surface_destroy(pdf);
        process_pdf_debug(input, fs::canonical("/proc/self/exe").parent_path());
        for (const auto* folder : {"output/contrast_docs", "output/denoise_docs", "output/rotated_docs", "output/detect_tables_docs", "output/text_layer_docs"}) {
            require(fs::file_size(fs::path(folder) / input) > 0, "Stage output missing");
        }
        for (const auto* folder : {"contrast_docs", "denoise_docs", "rotated_docs", "detect_tables_docs", "text_layer_docs", "json_docs", "codes"}) {
            require(!fs::exists(folder), "Output directories must not be created in the working directory root");
        }
        fs::path json_name = input;
        json_name.replace_extension(".json");
        require(fs::file_size(fs::path("output/json_docs") / json_name) > 0, "JSON output missing");
        require(!fs::exists("output/codes"), "Codes output created");
        fs::create_directories("output/codes");
        fs::copy_file(fs::path("output/json_docs") / json_name, fs::path("output/codes") / json_name);
        const auto codes_size = fs::file_size(fs::path("output/codes") / json_name);
        for (const auto* folder : {"output/contrast_docs", "output/denoise_docs", "output/rotated_docs", "output/detect_tables_docs", "output/text_layer_docs"})
            fs::remove(fs::path(folder) / input);
        bool refused = false;
        try { process_pdf_debug(input, fs::canonical("/proc/self/exe").parent_path()); } catch (const std::exception&) { refused = true; }
        require(refused && !fs::exists(fs::path("output/contrast_docs") / input),
                "All output conflicts must be checked before the first stage");
        fs::remove(fs::path("output/json_docs") / json_name);
        process_pdf_debug(input, fs::canonical("/proc/self/exe").parent_path());
        require(fs::file_size(fs::path("output/json_docs") / json_name) > 0,
                "Existing codes blocked processing");
        require(fs::file_size(fs::path("output/codes") / json_name) == codes_size,
                "Existing codes were modified");
        refused = false;
        try { run_stage("/bin/false", input); } catch (const std::exception&) { refused = true; }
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
        require(fs::is_regular_file(fs::path("output/rotated_docs") / blank), "Blank pipeline stopped too early");
        require(!fs::exists(fs::path("output/detect_tables_docs") / blank) &&
                !fs::exists(fs::path("output/text_layer_docs") / blank) &&
                !fs::exists("output/json_docs/blank.json") && !fs::exists("output/codes/blank.json"),
                "No-tables pipeline must skip downstream stages");
        fs::current_path(previous);
        fs::remove_all(directory);
        std::cout << "All pipeline tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Test failed: " << error.what() << '\n';
        return 1;
    }
}
