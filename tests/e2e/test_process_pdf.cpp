#include "pipeline/process_pdf.h"
#include "support/working_directory.h"
#include <nlohmann/json.hpp>
#include <cairo/cairo-pdf.h>
#include <cstdlib>
#include <fstream>
#include <sstream>
using namespace parsing::process_pdf;
using Json = nlohmann::ordered_json;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void fixture(const fs::path& path, bool tables) {
    auto* pdf = cairo_pdf_surface_create(path.c_str(), 600, 400);
    auto* context = cairo_create(pdf);
    for (int page = 0; page < 3; ++page) {
        cairo_set_source_rgb(context, 1, 1, 1);
        cairo_paint(context);
        if (tables && page != 1) {
            cairo_set_source_rgb(context, 0, 0, 0);
            cairo_select_font_face(context, "DejaVu Sans", CAIRO_FONT_SLANT_NORMAL,
                                   CAIRO_FONT_WEIGHT_NORMAL);
            cairo_set_font_size(context, 16);
            cairo_move_to(context, 150, 210);
            cairo_show_text(context, page == 0 ? "FIRST" : "LAST");
            cairo_set_line_width(context, 1);
            cairo_rectangle(context, 50, 50, 500, 300);
            cairo_stroke(context);
        }
        cairo_show_page(context);
    }
    cairo_destroy(context);
    cairo_surface_finish(pdf);
    require(cairo_surface_status(pdf) == CAIRO_STATUS_SUCCESS, "Cannot write fixture");
    cairo_surface_destroy(pdf);
}

Json capture_json(const fs::path& path, size_t workers = 2) {
    std::ostringstream output;
    auto* previous = std::cout.rdbuf(output.rdbuf());
    try {
        process_pdf(path, workers);
    } catch (...) {
        std::cout.rdbuf(previous);
        throw;
    }
    std::cout.rdbuf(previous);
    return Json::parse(output.str());
}

void require_failure(const fs::path& path, size_t workers = 2) {
    std::ostringstream output;
    auto* previous = std::cout.rdbuf(output.rdbuf());
    bool refused = false;
    try {
        process_pdf(path, workers);
    } catch (const std::exception&) {
        refused = true;
    } catch (...) {
        std::cout.rdbuf(previous);
        throw;
    }
    std::cout.rdbuf(previous);
    require(refused, "Invalid pipeline input accepted");
    require(output.str().empty(), "Failed pipeline printed a result");
}

int main() {
    try {
        test_support::WorkingDirectory directory;
        const fs::path input = "scan with spaces;test.pdf";
        fixture(input, true);
        const auto tables = capture_json(input, 2);
        const auto expected = Json::parse(R"([
            {"page": 1, "table": [["FIRST"]]},
            {"page": 2, "table": [["LAST"]]}
        ])");
        if (tables != expected) std::cerr << "Actual tables: " << tables.dump() << '\n';
        require(tables == expected, "Expected FIRST and LAST tables in filtered page order");
        require(!fs::exists("output"), "Output directory created");
        require(capture_json(input, 1) == tables, "Parallel and serial results differ");
        fixture("blank.pdf", false);
        require(capture_json("blank.pdf") == Json::array(), "Blank PDF must print an empty array");
        require(!fs::exists("output"), "Output directory created");
        for (size_t workers : {0, 33}) require_failure("blank.pdf", workers);
        std::ofstream("invalid.pdf") << "not a PDF";
        require_failure("invalid.pdf");
        require(!fs::exists("output"), "Failed pipeline created an output directory");
        std::cout << "All fast pipeline tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Test failed: " << error.what() << '\n';
        return 1;
    }
}
