#include "pipeline/process_pdf.h"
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
    auto* pdf = cairo_pdf_surface_create(path.c_str(), 288, 144);
    auto* context = cairo_create(pdf);
    for (int page = 0; page < 3; ++page) {
        cairo_set_source_rgb(context, 1, 1, 1);
        cairo_paint(context);
        if (tables && page != 1) {
            cairo_set_source_rgb(context, 0, 0, 0);
            cairo_set_font_size(context, 20);
            cairo_move_to(context, 30, 75);
            cairo_show_text(context, page == 0 ? "FIRST" : "LAST");
            cairo_set_line_width(context, 2);
            cairo_rectangle(context, 10, 20, 268, 100);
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
        require(output.str().empty(), "Failed pipeline printed a result");
        throw;
    }
    std::cout.rdbuf(previous);
    return Json::parse(output.str());
}

int main() {
    try {
        char pattern[] = "/tmp/process-pdf-fast-test-XXXXXX";
        require(mkdtemp(pattern) != nullptr, "Cannot create test directory");
        const fs::path directory(pattern);
        const auto previous = fs::current_path();
        fs::current_path(directory);
        const fs::path input = "scan with spaces;test.pdf";
        fixture(input, true);
        const auto tables = capture_json(input, 2);
        require(tables.size() == 2, "Expected two table pages");
        require(tables[0]["page"] == 1 && tables[1]["page"] == 2, "Filtered page order changed");
        require(!tables[0]["table"][0][0].get<std::string>().empty() &&
                !tables[1]["table"][0][0].get<std::string>().empty(), "OCR text lost");
        require(tables[0]["table"] != tables[1]["table"], "Distinct page content lost");
        require(!fs::exists("output"), "Output directory created");
        require(capture_json(input, 1) == tables, "Parallel and serial results differ");
        fixture("blank.pdf", false);
        require(capture_json("blank.pdf") == Json::array(), "Blank PDF must print an empty array");
        require(!fs::exists("output"), "Output directory created");
        bool refused = false;
        for (size_t workers : {0, 33}) {
            refused = false;
            try { capture_json("blank.pdf", workers); } catch (const std::exception&) { refused = true; }
            require(refused, "Invalid worker count accepted");
        }
        std::ofstream("invalid.pdf") << "not a PDF";
        refused = false;
        try { capture_json("invalid.pdf"); } catch (const std::exception&) { refused = true; }
        require(refused && !fs::exists("output/json_docs/invalid.json"), "Invalid input accepted");
        fs::current_path(previous);
        fs::remove_all(directory);
        std::cout << "All fast pipeline tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Test failed: " << error.what() << '\n';
        return 1;
    }
}
