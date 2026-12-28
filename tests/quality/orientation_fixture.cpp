#include "orientation_fixture.h"
#include "fixture_writer.h"
#include "io/files.h"
#include "io/subprocess.h"
#include "pdf/render.h"
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace quality {
namespace {
using nlohmann::json;
using namespace parsing;
namespace fs = std::filesystem;

struct Cell {
    int column;
    std::string text;
    int colspan = 1, rowspan = 1;
    bool vertical = false;
};
struct Table {
    std::string id;
    int columns, width, height; // Uniform column width and row height in points.
    std::vector<std::vector<Cell>> rows;
    bool informative = true;
};
const Table invoice{"invoice",
                    3,
                    120,
                    60,
                    {{{0, "Invoice Счёт", 3}},
                     {{0, "Москва\nРоссия", 1, 2}, {1, "12.03.2024"}, {2, "15%"}},
                     {{1, "-12,50"}, {2, ""}},
                     {{0, "London"}, {1, "1 234,56"}, {2, "0012"}}}};
const Table numbers{"numbers",
                    3,
                    116,
                    52,
                    {{{0, "12345"}, {1, "56789"}, {2, "32147"}},
                     {{0, "24713"}, {1, "70125"}, {2, "42315"}},
                     {{0, "12173"}, {1, "54321"}, {2, "72431"}}}};
const Table symmetric{"symmetric", 2, 80, 48, {{{0, "808"}, {1, "0"}}, {{0, "0"}, {1, "808"}}},
                      false};
const Table headers{"headers",
                    3,
                    112,
                    80,
                    {{{0, "Code", 1, 1, true}, {1, "Item"}, {2, "Price"}},
                     {{0, "12345"}, {1, "Paper"}, {2, "1200"}},
                     {{0, "71532"}, {1, "Pencil"}, {2, "315"}}}};
const Table english{"english",
                    3,
                    114,
                    50,
                    {{{0, "North"}, {1, "East"}, {2, "West"}},
                     {{0, "Green"}, {1, "Blue"}, {2, "Orange"}},
                     {{0, "June"}, {1, "July"}, {2, "August"}}}};
const Table russian{"russian",
                    3,
                    114,
                    50,
                    {{{0, "Отдел"}, {1, "Город"}, {2, "Месяц"}},
                     {{0, "Склад"}, {1, "Казань"}, {2, "Март"}},
                     {{0, "Продажи"}, {1, "Тула"}, {2, "Август"}}}};

struct Placement {
    const Table& table;
    int content_cw, skew_cw = 0;
    int x = 210, y = 210; // Center; metadata turns only occur on centered square pages.
};
struct Page {
    std::vector<Placement> tables;
    int page_cw = 0;
    int height = 420;
};

std::vector<Page> corpus() {
    std::vector<Page> pages;
    for (int angle : {0, 90, 180, 270}) pages.push_back({{{invoice, angle}}});
    for (int angle : {90, 180, 270}) pages.push_back({{{invoice, angle, angle == 180 ? -2 : 2}}});
    for (int angle : {90, 180, 270}) pages.push_back({{{invoice, 0}}, angle});
    pages.push_back({{{invoice, 270}}, 90});
    for (const auto* table : {&numbers, &symmetric})
        for (int angle : {0, 90, 180, 270}) pages.push_back({{{*table, angle}}});
    pages.push_back({{{headers, 0}}});
    pages.push_back({{{english, 180, 0, 210, 135}, {russian, 90, 0, 210, 420}}, 0, 624});
    return pages;
}

void draw_cell(cairo_t* cr, const Cell& cell, const cv::Rect& box) {
    cairo_rectangle(cr, box.x, box.y, box.width, box.height);
    cairo_stroke(cr);
    cairo_save(cr);
    cairo_translate(cr, box.x + box.width / 2.0, box.y + box.height / 2.0);
    if (cell.vertical) cairo_rotate(cr, -CV_PI / 2);
    double y = cell.text.find('\n') == std::string::npos ? 6 : -6;
    std::istringstream lines(cell.text);
    for (std::string line; std::getline(lines, line); y += 24) {
        cairo_text_extents_t extents;
        cairo_text_extents(cr, line.c_str(), &extents);
        if (extents.width + 8 > (cell.vertical ? box.height : box.width))
            throw std::logic_error("Orientation fixture text exceeds cell width");
        cairo_move_to(cr, -extents.x_bearing - extents.width / 2, y);
        cairo_show_text(cr, line.c_str());
    }
    cairo_restore(cr);
}

void draw_table(cairo_t* cr, const Placement& placement, int page, int metadata, json& expected,
                json& labels) {
    const auto& [table, content, skew, x, y] = placement;
    const int width = table.columns * table.width;
    const int height = static_cast<int>(table.rows.size()) * table.height;
    cairo_save(cr);
    cairo_translate(cr, x, y);
    cairo_rotate(cr, (content + skew) * CV_PI / 180);
    cairo_translate(cr, -width / 2.0, -height / 2.0);
    json cells = json::array(), rows = json::array();
    for (const auto& row : table.rows) {
        const int r = static_cast<int>(rows.size());
        auto& values = rows.emplace_back(json::array());
        for (const auto& cell : row) {
            draw_cell(cr, cell,
                      {cell.column * table.width, r * table.height, cell.colspan * table.width,
                       cell.rowspan * table.height});
            values.push_back(cell.text);
            cells.push_back({{"row", r},
                             {"column", cell.column},
                             {"rowspan", cell.rowspan},
                             {"colspan", cell.colspan},
                             {"vertical", cell.vertical}});
        }
    }
    cairo_restore(cr);
    expected.push_back({{"page", page}, {"table", rows}});
    labels.push_back({{"sourcePage", page},
                      {"id", table.id},
                      {"center", {x, y}},
                      {"uprightSize", {width, height}},
                      {"cells", cells},
                      {"contentCW", content},
                      {"pageCW", metadata},
                      {"skewCW", skew},
                      {"correctionCW", (360 - (content + metadata) % 360) % 360},
                      {"informative", table.informative}});
}

void draw_native(const fs::path& path, const std::vector<Page>& pages, json& expected,
                 json& labels) {
    auto surface = fixture_pdf(path, 420, 420);
    pdf::Context context(cairo_create(surface.get()), cairo_destroy);
    auto* cr = context.get();
    cairo_select_font_face(cr, "DejaVu Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(cr, 18);
    cairo_set_line_width(cr, 1);
    int number = 0;
    for (const auto& page : pages) {
        ++number;
        cairo_pdf_surface_set_size(surface.get(), 420, page.height);
        if (page.tables.size() > 1) {
            cairo_move_to(cr, 28, 34);
            cairo_show_text(cr, "Unrelated upright heading");
        }
        for (const auto& table : page.tables)
            draw_table(cr, table, number, page.page_cw, expected, labels);
        cairo_show_page(cr);
    }
    pdf::check_cairo(cairo_status(cr));
    cairo_surface_finish(surface.get());
    pdf::check_cairo(cairo_surface_status(surface.get()));
}

void scan(const fs::path& source, const fs::path& path) {
    const auto document = pdf::open_document(source);
    const pdf::Renderer renderer;
    auto surface = fixture_pdf(path, 420, 420);
    pdf::Context context(cairo_create(surface.get()), cairo_destroy);
    for (int i = 0; i < document->pages(); ++i) {
        const auto page = pdf::load_page(*document, i);
        auto image = renderer.render(*page, 288, "Cannot render orientation fixture");
        const auto box = page->page_rect();
        pdf::append_page(surface.get(), context.get(), pdf::pixel_view(image), box.width(),
                         box.height());
    }
    cairo_surface_finish(surface.get());
    pdf::check_cairo(cairo_surface_status(surface.get()));
}
} // namespace

void write_orientation_fixture(const fs::path& directory) {
    if (!fs::create_directory(directory)) throw std::runtime_error("Use a new directory");
    const auto work = io::Temporary::directory((fs::absolute(directory) / "draw-XXXXXX").string(),
                                               "Cannot create fixture workspace");
    const auto pages = corpus();
    json expected = json::array(), labels = json::array();
    draw_native(work.path() / "native.pdf", pages, expected, labels);
    // Rasterize before applying /Rotate so the two PDFs exercise identical metadata.
    scan(work.path() / "native.pdf", work.path() / "scan.pdf");
    for (const auto* name : {"native.pdf", "scan.pdf"}) {
        std::vector<std::string> args{(work.path() / name).string(), "--deterministic-id"};
        for (size_t i = 0; i < pages.size(); ++i)
            if (pages[i].page_cw)
                args.push_back("--rotate=" + std::to_string(pages[i].page_cw) + ":" +
                               std::to_string(i + 1));
        args.push_back(fs::absolute(directory / name).string());
        if (io::run_process("qpdf", args, io::ExecutableLookup::SearchPath, "start qpdf",
                            "wait for qpdf"))
            throw std::runtime_error("Cannot set PDF page rotations");
    }
    save_labels(directory / "expected.json", expected);
    save_labels(directory / "labels.json", labels);
}
} // namespace quality
