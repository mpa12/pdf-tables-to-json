#include "office_fixture.h"
#include "pdf/raster_writer.h"
#include <nlohmann/json.hpp>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace quality {
namespace {
using nlohmann::json;
using parsing::pdf::Context;
using parsing::pdf::Surface;
using Rows = std::vector<std::vector<std::string>>;
const Rows rows{{"Цена"}, {"0012", "-12,50", ""}, {"Москва\nРоссия", "1 234,56", "789"}};
const Rows footer{{"Итого", "42"}};
constexpr int width = 490, height = 360;

void label(cairo_t* cr, int x, int y, const std::string& value) {
    cairo_select_font_face(cr, "DejaVu Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(cr, 20);
    std::istringstream lines(value);
    for (std::string line; std::getline(lines, line); y += 26) {
        cairo_move_to(cr, x, y);
        cairo_show_text(cr, line.c_str());
    }
}

void rules(cairo_t* cr) {
    cairo_save(cr);
    cairo_set_source_rgb(cr, 0.88, 0.93, 0.98);
    cairo_rectangle(cr, 20, 50, 450, 60);
    cairo_fill(cr);
    cairo_set_source_rgb(cr, 0.12, 0.3, 0.55);
    cairo_set_line_width(cr, 0.6);
    cairo_rectangle(cr, 20, 50, 450, 200);
    for (int y : {110, 180}) {
        cairo_move_to(cr, 20, y);
        cairo_line_to(cr, 470, y);
    }
    for (int x : {170, 320}) {
        cairo_move_to(cr, x, 110);
        cairo_line_to(cr, x, 250);
    }
    cairo_stroke(cr);
    cairo_restore(cr);
}

void first_column(cairo_t* cr) {
    label(cr, 40, 88, rows[0][0]);
    label(cr, 40, 152, rows[1][0]);
    label(cr, 40, 209, rows[2][0]);
}

void other_columns(cairo_t* cr) {
    for (int i : {1, 2})
        for (int j : {1, 2}) label(cr, 40 + j * 150, 82 + i * 70, rows[i][j]);
}

void scan(cairo_t* page, bool partial) {
    constexpr int scale = 4;
    Surface image(cairo_image_surface_create(CAIRO_FORMAT_RGB24, width * scale, height * scale),
                  cairo_surface_destroy);
    Context raster(cairo_create(image.get()), cairo_destroy);
    auto* cr = raster.get();
    cairo_scale(cr, scale, scale);
    cairo_set_source_rgb(cr, 1, 1, 1);
    cairo_paint(cr);
    rules(cr);
    cairo_set_source_rgb(cr, 0, 0, 0);
    if (!partial) first_column(cr);
    other_columns(cr);
    parsing::pdf::check_cairo(cairo_status(cr));
    cairo_save(page);
    cairo_scale(page, 1.0 / scale, 1.0 / scale);
    cairo_set_source_surface(page, image.get(), 0, 0);
    cairo_paint(page);
    cairo_restore(page);
    if (partial) first_column(page);
}

void draw(const std::filesystem::path& path, bool ruled) {
    Surface pdf(cairo_pdf_surface_create(path.c_str(), width, height), cairo_surface_destroy);
    cairo_pdf_surface_set_metadata(pdf.get(), CAIRO_PDF_METADATA_CREATE_DATE,
                                   "2000-01-01T00:00:00Z");
    Context context(cairo_create(pdf.get()), cairo_destroy);
    auto* cr = context.get();
    if (ruled) {
        label(cr, 40, 80, "This page has no table.");
        cairo_show_page(cr);
        rules(cr);
    }
    first_column(cr);
    other_columns(cr);
    if (ruled) {
        cairo_set_line_width(cr, 1);
        cairo_rectangle(cr, 20, 280, 450, 60);
        cairo_move_to(cr, 245, 280);
        cairo_line_to(cr, 245, 340);
        cairo_stroke(cr);
        label(cr, 40, 318, footer[0][0]);
        label(cr, 265, 318, footer[0][1]);
        cairo_show_page(cr);
        scan(cr, false);
        cairo_show_page(cr);
        scan(cr, false);
        label(cr, 40, 32, "OUTSIDE");
        cairo_show_page(cr);
        scan(cr, true);
    }
    cairo_show_page(cr);
    parsing::pdf::check_cairo(cairo_status(cr));
    cairo_surface_finish(pdf.get());
    parsing::pdf::check_cairo(cairo_surface_status(pdf.get()));
}

void save(const std::filesystem::path& path, const json& labels) {
    std::ofstream out;
    out.exceptions(std::ios::failbit | std::ios::badbit);
    out.open(path);
    out << labels.dump(2) << '\n';
    out.close();
}
} // namespace

void write_office_fixture(const std::filesystem::path& directory) {
    if (!std::filesystem::create_directory(directory))
        throw std::runtime_error("Use a new directory");
    draw(directory / "ruled.pdf", true);
    draw(directory / "borderless.pdf", false);
    json labels = json::array({{{"page", 1}, {"table", rows}}});
    save(directory / "borderless.json", labels);
    labels.push_back({{"page", 1}, {"table", footer}});
    for (int page : {2, 3, 4}) labels.push_back({{"page", page}, {"table", rows}});
    save(directory / "retained.json", labels);
    for (auto& table : labels) table["page"] = table.at("page").get<int>() + 1;
    save(directory / "source.json", labels);
}
} // namespace quality
