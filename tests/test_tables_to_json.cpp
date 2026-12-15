#include "tables/tables_to_json.h"
using namespace parsing::tables_to_json;
#include <cairo/cairo-pdf.h>
#include <sstream>

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

int main(int argc, char** argv) {
    // Optional real-document regression (read-only; never exports beside input).
    if (argc >= 2 && std::string(argv[1]) != "-") {
        std::unique_ptr<poppler::document> document(poppler::document::load_from_file(argv[1]));
        require(document && document->pages() >= 4, "Open regression PDF");
        const auto adjacent = [&](int index, const std::string& left, const std::string& right) {
            std::unique_ptr<poppler::page> page(document->create_page(index));
            require(page != nullptr, "Open regression page");
            for (const auto& table : extract_page(*page)) for (const auto& row : table)
                for (size_t c = 1; c < row.size(); ++c)
                    if (row[c - 1] == left && row[c] == right) return true;
            return false;
        };
        const auto has_row = [&](int index, const std::vector<std::string>& expected) {
            std::unique_ptr<poppler::page> page(document->create_page(index));
            require(page != nullptr, "Open regression page");
            for (const auto& table : extract_page(*page)) for (const auto& row : table)
                if (row == expected) return true;
            return false;
        };
        require(has_row(1, {"", "Налог на добавленную стоимость по\nприобретенным ценностям",
                           "1220", "2 619", "3493", "2261"}),
                "Real page 2 has no scratch-created empty cell after 1220");
        require(has_row(1, {"", "Дебиторская задолженность", "1230", "2 843 795", "1 431 659", "1 757 142"}),
                "Real page 2 preserves the complete 1230 row");
        require(has_row(3, {"", "Отложенные налоговые обязательства", "1420", "660", "32", "6970"}),
                "Real page 4 preserves the complete 1420 row");
        require(adjacent(1, "Дебиторская задолженность", "1230"),
                "Real page 2 retains the label immediately before 1230");
        require(adjacent(3, "1420", "660"), "Real page 4 retains 660 immediately after 1420");
    }
    // A second optional fixture is the v2 document with fragmented right-hand
    // T junctions. Only its affected page is rendered; no JSON is written.
    if (argc == 3) {
        std::unique_ptr<poppler::document> document(poppler::document::load_from_file(argv[2]));
        require(document && document->pages() >= 2, "Open v2 regression PDF");
        std::unique_ptr<poppler::page> page(document->create_page(1));
        bool found = false;
        for (const auto& table : extract_page(*page)) for (const auto& row : table)
            if (row == std::vector<std::string>{"4.1114,\n240-2",
                    "Запасы\nсырье, материалы и другие аналогичные ценности",
                    "1210", "15 400", "12 368", "13 847"}) found = true;
        require(found, "Real v2 page 2 retains 13 847 in the complete 1210 row");
    }
    const auto grid = [](const std::vector<int>& xs, const std::vector<int>& ys) {
        cv::Mat image(400, 400, CV_8UC3, cv::Scalar(255, 255, 255));
        for (int x : xs) cv::line(image, {x, ys.front()}, {x, ys.back()}, {0, 0, 0});
        for (int y : ys) cv::line(image, {xs.front(), y}, {xs.back(), y}, {0, 0, 0});
        return image;
    };
    // Reproduce a rule whose last 18 pixels contain short ink islands that
    // cannot meet the detector's minimum run length. The two-pixel gaps are
    // visible in the source; blindly closing the mask is not needed.
    cv::Mat junction(800, 1000, CV_8UC3, cv::Scalar(255, 255, 255));
    for (int x : {100, 400, 700})
        cv::line(junction, {x, 100}, {x, 400}, {0, 0, 0});
    for (int y : {100, 200, 300, 400})
        cv::line(junction, {100, y}, {700, y}, {0, 0, 0});
    const auto intact_junction = junction.clone();
    for (int x : {682, 688, 694})
        junction(cv::Rect(x, 200, 2, 1)).setTo(cv::Scalar(255, 255, 255));
    const std::vector<Word> junction_words = {
        {30, 55, 45, 65, "1210"}, {120, 55, 145, 65, "13 847"}};
    require(extract_tables(junction_words, junction) == extract_tables(junction_words, intact_junction),
            "Source-supported fragmented tail closes its existing T junction");
    require(extract_tables({}, junction) == extract_tables({}, intact_junction),
            "Junction repair preserves genuine empty cells independently of text");
    cv::Mat horizontal_junction;
    cv::transpose(junction, horizontal_junction);
    cv::Mat horizontal_intact;
    cv::transpose(intact_junction, horizontal_intact);
    require(extract_tables({}, horizontal_junction) == extract_tables({}, horizontal_intact),
            "Fragmented vertical T junction is repaired symmetrically");
    auto open_junction = intact_junction.clone();
    open_junction(cv::Rect(682, 200, 18, 1)).setTo(cv::Scalar(255, 255, 255));
    require(extract_tables({}, open_junction) != extract_tables({}, intact_junction),
            "An unsupported open border is not repaired");
    auto image = grid({10, 140, 280}, {10, 40, 70, 120});
    const std::vector<Word> words = {
        {150, 42, 170, 52, "10"}, {20, 12, 50, 22, "Товар"},
        {150, 12, 180, 22, "Цена"}, {20, 42, 60, 52, "Red"},
        {65, 42, 100, 52, "apple"}, {20, 54, 60, 64, "second"}
    };
    require(extract_tables(words, image, 72) == std::vector<Table>{{
            {"Товар", "Цена"}, {"Red apple\nsecond", "10"}, {"", ""}}},
            "Rules preserve multiline text, empty rows and Unicode");
    image = grid({10, 140, 280}, {10, 24, 38});
    require(extract_tables({{20, 12, 60, 22, "First"}, {20, 26, 60, 36, "Second"}}, image, 72)
            == std::vector<Table>{{{"First", ""}, {"Second", ""}}},
            "Closely spaced rows stay separate across a rule");
    image = grid({10, 140, 280}, {10, 50, 90});
    // Remove only the divider, preserving the enclosing horizontal rules.
    // Thick rounded white strokes would also cut holes in those rules.
    cv::line(image, {140, 11}, {140, 49}, {255, 255, 255}, 1);
    require(extract_tables({{160, 20, 200, 30, "Span"}}, image, 72)
            == std::vector<Table>{{{"Span"}, {"", ""}}}, "Horizontal span creates only one actual cell");
    image = grid({10, 140, 280}, {10, 50, 90});
    cv::line(image, {11, 50}, {139, 50}, {255, 255, 255}, 1);
    require(extract_tables({{20, 60, 60, 70, "Span"}}, image, 72)
            == std::vector<Table>{{{"Span", ""}, {""}}}, "Vertical span has no fabricated covered cell");
    image = grid({10, 280}, {10, 50, 90});
    cv::line(image, {100, 10}, {100, 50}, {0, 0, 0});
    cv::line(image, {180, 50}, {180, 90}, {0, 0, 0});
    require(extract_tables({}, image, 72) == std::vector<Table>{{{"", ""}, {"", ""}}},
            "Different column boundaries do not create phantom cells");
    image = grid({10, 100}, {10, 60});
    cv::rectangle(image, {200, 10}, {300, 60}, {0, 0, 0});
    require(extract_tables({}, image, 72).size() == 2, "Side-by-side empty tables");
    image.setTo(cv::Scalar(255, 255, 255));
    require(extract_tables(words, image, 72).empty(), "No whitespace fallback without rules");
    cv::line(image, {10, 10}, {100, 10}, {0, 0, 0});
    cv::line(image, {10, 10}, {10, 60}, {0, 0, 0});
    cv::line(image, {100, 10}, {100, 60}, {0, 0, 0});
    require(extract_tables({}, image, 72).empty(), "Open frames are skipped");
    // A scanned border spur makes a narrow slit, not a missing or merged cell.
    // Match the sample's ~48px-high cell at 300 DPI and near-full-height spur.
    cv::Mat spurred(800, 1000, CV_8UC3, cv::Scalar(255, 255, 255));
    for (int x : {100, 250, 560, 850})
        cv::line(spurred, {x, 200}, {x, 250}, {0, 0, 0});
    for (int y : {200, 250})
        cv::line(spurred, {100, y}, {850, y}, {0, 0, 0});
    const std::vector<Word> spur_words = {
        {30, 50, 45, 57, "1420"}, {100, 50, 112, 57, "660"}};
    cv::line(spurred, {315, 200}, {315, 245}, {0, 0, 0});
    require(extract_tables(spur_words, spurred) == std::vector<Table>{{{"1420", "660", ""}}},
            "Narrow border spur preserves 660 after 1420 and a real empty cell");
    cv::Mat transposed;
    cv::transpose(spurred, transposed);
    require(extract_tables({{50, 30, 57, 45, "1420"}, {50, 100, 57, 112, "660"}}, transposed)
            == std::vector<Table>{{{"1420"}, {"660"}, {""}}},
            "Horizontal narrow border spur preserves actual rows too");
    cv::rectangle(spurred, {307, 200}, {323, 240}, {0, 0, 0}, cv::FILLED);
    require(extract_tables(spur_words, spurred) == std::vector<Table>{{{"1420", ""}}},
            "Broad nonrectangular indentation is not repaired as a cell");
    cv::Mat scratched(800, 1000, CV_8UC3, cv::Scalar(255, 255, 255));
    for (int x : {100, 250, 560, 850})
        cv::line(scratched, {x, 100}, {x, 400}, {0, 0, 0}, 5);
    for (int y : {100, 200, 300, 400})
        cv::line(scratched, {100, y}, {850, y}, {0, 0, 0}, 5);
    const auto clean = scratched.clone();
    const std::vector<Word> scratch_words = {
        {30, 55, 45, 65, "1220"}, {100, 55, 112, 65, "2619"}};
    cv::line(scratched, {310, 175}, {310, 330}, {0, 0, 0});
    require(extract_tables(scratch_words, scratched) == extract_tables(scratch_words, clean),
            "Thin scratch with two dangling ends does not split a numeric cell");
    require(extract_tables({}, scratched) == extract_tables({}, clean),
            "Scratch repair is geometric and preserves genuinely empty cells");
    auto divided = clean.clone();
    cv::line(divided, {310, 200}, {310, 300}, {0, 0, 0});
    require(extract_tables({}, divided).at(0).at(1).size() == 4,
            "A genuine thin row-local divider without dangling ends is preserved");
    divided = clean.clone();
    cv::line(divided, {310, 100}, {310, 400}, {0, 0, 0});
    require(extract_tables({}, divided).at(0).at(1).size() == 4,
            "A genuine thin continuous column divider is preserved");
    divided = clean.clone();
    cv::line(divided, {310, 175}, {310, 330}, {0, 0, 0}, 5);
    require(extract_tables({}, divided).at(0).at(1).size() == 4,
            "A rule-width divider is not classified as a thin scratch");
    require(json_string("\"\\\n\t\r\x01") == "\"\\\"\\\\\\u000a\\u0009\\u000d\\u0001\"",
            "Escape JSON controls");
    require(json_string("Яблоко") == "\"Яблоко\"", "Preserve UTF-8");
    std::ostringstream serialized;
    write_table(serialized, 2, {{"A", ""}});
    require(serialized.str() == "  {\"page\": 2, \"table\": [\n    [\"A\", \"\"]\n  ]}", "JSON schema");

    char directory[] = "/tmp/test_tables_to_json_XXXXXX";
    require(mkdtemp(directory) != nullptr, "Create test directory");
    const auto original = fs::current_path();
    fs::current_path(directory);
    try {
        cairo_surface_t* surface = cairo_pdf_surface_create("sample.pdf", 400, 400);
        cairo_t* context = cairo_create(surface);
        cairo_select_font_face(context, "DejaVu Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
        cairo_set_font_size(context, 12);
        for (int page = 0; page < 2; ++page) {
            cairo_set_line_width(context, 0.6);
            for (double x : {10., 190., 350.}) {
                cairo_move_to(context, x, 20); cairo_line_to(context, x, 70);
            }
            for (double y : {20., 45., 70.}) {
                cairo_move_to(context, 10, y); cairo_line_to(context, 350, y);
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
        const std::string json((std::istreambuf_iterator<char>(input)), {});
        require(json.find("\"page\": 1") != std::string::npos &&
                json.find("\"page\": 2") != std::string::npos, "Page numbering");
        require(json.find("\"page\": 3") == std::string::npos, "Skip blank pages");
        require(json.find("[\"Apple\", \"10\"]") != std::string::npos, "Extract actual PDF words");
        bool rejected = false;
        try { process_pdf("sample.pdf"); } catch (const std::exception&) { rejected = true; }
        require(rejected, "Reject overwrite");
        rejected = false;
        try { process_pdf(fs::absolute("sample.pdf")); } catch (const std::exception&) { rejected = true; }
        require(rejected, "Reject absolute path");
        rejected = false;
        try { process_pdf("missing.pdf"); } catch (const std::exception&) { rejected = true; }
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
