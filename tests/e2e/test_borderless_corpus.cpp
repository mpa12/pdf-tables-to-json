#include "support/borderless_pdf.h"
#include "debug/trace_pdf.h"
#include "io/subprocess.h"
#include "support/working_directory.h"
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>
#include <poppler/cpp/poppler-document.h>
#include <fstream>
#include <iostream>
#include <memory>
#include <sstream>

namespace {
using namespace parsing::tables_to_json;
using namespace test_support;
using namespace parsing::process_pdf;
using nlohmann::json;

json serialized(const ProcessingResult& result) {
    std::ostringstream out;
    write_result(out, result);
    return json::parse(out.str());
}

struct Scores {
    size_t tp = 0, fp = 0, fn = 0, matched = 0, predicted = 0, expected = 0;

    void score(const char* path, const Table& rows, bool positive, const nlohmann::json& output) {
        const nlohmann::json label = {{"page", 1}, {"table", rows}};
        bool found = false;
        if (positive)
            for (const auto& row : rows) expected += row.size();
        for (const auto& entry : output) {
            const auto& table = entry.at("table");
            for (const auto& row : table) predicted += row.size();
            if (positive && !found && entry == label) {
                ++tp;
                found = true;
            } else {
                ++fp;
                std::cout << "FP " << path << ' ' << entry << '\n';
            }
        }
        if (positive && !found) {
            ++fn;
            std::cout << "FN " << path << '\n';
        }
        // One reference table at most. Compare literal strings at their original positions.
        if (!positive || output.empty() || output.front().at("page") != 1) return;
        const auto& first = output.front().at("table");
        for (size_t r = 0; r < rows.size() && r < first.size(); ++r)
            for (size_t c = 0; c < rows[r].size() && c < first[r].size(); ++c)
                if (first[r][c] == rows[r][c]) ++matched;
    }

    void print(const char* name) const {
        std::cout << name << " TP=" << tp << " FP=" << fp << " FN=" << fn << " exact=" << matched
                  << " predicted=" << predicted << " expected=" << expected << '\n';
    }
};

TEST(BorderlessCorpus, NativePdfToExactJson) {
    WorkingDirectory directory;
    Scores direct, disabled, enabled;
    auto check = [&](const char* path, const Table& rows, bool positive, Rules rules = Rules::None,
                     double scale = 1., Layout layout = Layout::Plain) {
        SCOPED_TRACE(path);
        text_pdf(path, rows, rules, scale, layout);
        std::unique_ptr<poppler::document> doc(poppler::document::load_from_file(path));
        ASSERT_TRUE(doc);
        std::unique_ptr<poppler::page> page(doc->create_page(0));
        ASSERT_TRUE(page);
        const auto words = page_words(*page);
        if (!rows.empty()) {
            ASSERT_FALSE(words.empty());
        }
        auto tables = export_grid(experimental::borderless(words, {}));
        auto output = nlohmann::json::array();
        for (const auto& table : tables) {
            std::ostringstream out;
            write_table(out, 1, table);
            output.push_back(nlohmann::json::parse(out.str()));
        }
        direct.score(path, rows, positive, output);
        if (positive && std::string_view(path) != "names.pdf") {
            EXPECT_EQ(tables, std::vector<Table>{rows});
        } else {
            EXPECT_TRUE(tables.empty());
        }
        const auto control = parsing::process_pdf::process_pdf(path, 1);
        disabled.score(path, rows, positive, serialized(control));
        std::vector<PageMetrics> pages;
        const auto result = measure_pdf(path, 1, pages, TextMode::automatic, Borderless::enabled);
        ASSERT_EQ(pages.size(), 1u);
        enabled.score(path, rows, positive, serialized(result));
        if (rules != Rules::Inner) {
            EXPECT_EQ(serialized(result), output);
        }
        if (control.front().kept) {
            EXPECT_FALSE(pages.front().grid_decision.borderless);
            EXPECT_EQ(serialized(result), serialized(control));
        } else {
            if (!positive) {
                EXPECT_FALSE(result.front().kept);
            }
            EXPECT_EQ(result.front().kept, !result.front().tables.empty());
            EXPECT_EQ(result.front().kept, pages.front().grid_decision.borderless);
            EXPECT_EQ(pages.front().ocr_calls, 0u);
            EXPECT_TRUE(pages.front().coverage.empty());
        }
    };
    check("plain.pdf", amounts, true);
    check("underline.pdf", amounts, true, Rules::Header, 1.4);
    check("vertical.pdf", amounts, true, Rules::Vertical, 0.8);
    check("horizontal.pdf", amounts, true, Rules::Horizontal);
    check("inner.pdf", amounts, true, Rules::Inner);
    check("rates.pdf", {{"Alpha", "0,01"}, {"Beta", "10,20"}, {"Gamma", "3,00"}}, true);
    check("codes.pdf",
          {{"ID", "Units", "Region"},
           {"001", "12", "East"},
           {"002", "23", "West"},
           {"003", "45", "North"}},
          true);
    // The two left-aligned text columns are indistinguishable from parallel lists.
    check("names.pdf",
          {{"Town", "Region"}, {"Rome", "Lazio"}, {"Milan", "Lombardy"}, {"Turin", "Piedmont"}},
          true);
    check("short.pdf", {{"Item", "Cost"}, {"Ink", "2.00"}, {"Tape", "5.00"}}, true);
    check("paragraph.pdf",
          {{"This short paragraph runs across several lines of normal text."},
           {"It contains 12 numbers and dates such as 2024."},
           {"The final line finishes the thought."}},
          false);
    check("list.pdf",
          {{"1.", "Start here"},
           {"2.", "Read the notes"},
           {"3.", "Check the result"},
           {"4.", "Finish"}},
          false);
    check("columns.pdf",
          {{"One short line", "A second column", "Third passage"},
           {"Some words", "Some more words", "Even more"},
           {"Another line", "The final phrase", "The end"},
           {"Last sentence", "More prose", "Next page"}},
          false);
    check("contents.pdf",
          {{"1", "Introduction", "2"},
           {"2", "Main discussion", "7"},
           {"3", "Examples", "14"},
           {"4", "Conclusion", "18"}},
          false);
    check("leaders.pdf", {{"Preface ....", "3"}, {"Summary ....", "8"}, {"Index ....", "13"}},
          false);
    check("headings.pdf", {{"Annual report", "2024", "Volume"}, {"Part one", "2025", "Appendix"}},
          false);
    check("captions.pdf",
          {{"Figure 1", "A view"}, {"Figure 2", "An example"}, {"Figure 3", "The result"}}, false);
    check("numbers.pdf", {{"123"}, {"44.50"}, {"700"}}, false);
    check("empty.pdf", {}, false);
    direct.print("words");
    disabled.print("off");
    enabled.print("on");
    check("words.pdf",
          {{"Name", "Area", "Language"},
           {"Anna", "North", "Italian"},
           {"Louis", "West", "English"},
           {"Liz", "Southwest", "Thai"}},
          true, Rules::None, 1, Layout::Mixed);
    check("short-stock.pdf",
          {{"Part", "Units", "Price"}, {"Bolt", "4", "1.50"}, {"Gear", "52", "29.00"}}, true,
          Rules::Header);
    check("blank.pdf",
          {{"Item", "Units", "Rate"},
           {"Tape", "13", "4.50"},
           {"Paper", "", "14.00"},
           {"Pens", "5", "6.00"}},
          true);
    check("wrap.pdf",
          {{"Item", "Units", "Rate"},
           {"Blue\nink", "7", "1.50"},
           {"Paper", "12", "23.40"},
           {"Clip", "4", "0.99"}},
          true, Rules::None, 1, Layout::Wrapped);
    check("mixed.pdf",
          {{"Item", "Units", "Fee"},
           {"A", "4", "0.10"},
           {"Large part", "112", "1000.20"},
           {"Pen", "32", "12.30"}},
          true, Rules::None, 1, Layout::Mixed);
    check("spanning.pdf",
          {{"Warehouse inventory and retail prices for the current reporting period"},
           {"Item", "Units", "Rate"},
           {"Tape", "13", "4.50"},
           {"Paper", "25", "14.00"},
           {"Pens", "5", "6.00"}},
          true, Rules::None, 1, Layout::Spanning);
    check("partial.pdf",
          {{"Material", "Units", "Total"},
           {"Ink", "15", "3.25"},
           {"Steel", "200", "240.00"},
           {"Oil", "2", "4.90"}},
          true, Rules::Horizontal, 1.25, Layout::Mixed);
    check("prose.pdf",
          {{"The year 2021 ended."},
           {"The next year began."},
           {"They sold paper for 2.50."},
           {"Terms apply."}},
          false);
    check("numbered.pdf",
          {{"001", "First point"}, {"002", "Read on"}, {"003", "Next step"}, {"004", "Finish"}},
          false);
    check("parallel.pdf",
          {{"North", "South", "East"},
           {"One", "Other", "Another"},
           {"Then", "Later", "Now"},
           {"Finally", "Again", "Once"}},
          false);
    check("chapters.pdf", {{"Chapter", "Page"}, {"One", "001"}, {"Two", "008"}, {"Three", "015"}},
          false);
    check("dotted.pdf",
          {{"Start ....", "3", "A"}, {"Middle ....", "8", "B"}, {"Last ....", "19", "C"}}, false);
    check("addresses.pdf",
          {{"West office", "East office"},
           {"12 Hill Road", "21 Town Road"},
           {"London", "Paris"},
           {"UK", "France"}},
          false);
    check("signatures.pdf",
          {{"Prepared", "Alice", "01.01.2025"},
           {"Checked", "Bob", "02.01.2025"},
           {"Signed", "Carl", "03.01.2025"}},
          false);
    check("dates.pdf",
          {{"Received", "2025-01-02"}, {"Approved", "2025-01-02"}, {"Sent", "2025-01-02"}}, false);
    check("pages.pdf", {{"Report", "7"}, {"Report", "8"}, {"Report", "9"}}, false);
    direct.print("words");
    disabled.print("off");
    enabled.print("on");
    EXPECT_EQ(direct.fp, 0u);
    EXPECT_EQ(direct.fn, 1u);
    EXPECT_EQ(direct.tp, 15u);
    EXPECT_EQ(direct.matched, 166u);
    EXPECT_EQ(direct.expected, 174u);
    EXPECT_EQ(disabled.tp, 0u);
    EXPECT_EQ(disabled.fp, 1u);
    EXPECT_EQ(disabled.fn, 16u);
    EXPECT_EQ(enabled.tp, 14u);
    EXPECT_EQ(enabled.fp, 1u);
    EXPECT_EQ(enabled.fn, 2u);
    EXPECT_EQ(enabled.matched, 154u);
    EXPECT_EQ(enabled.predicted, 156u);
    EXPECT_EQ(enabled.expected, 174u);
}

TEST(BorderlessCorpus, OrdersPagesAndGroupsWithoutDuplicatingRuledTables) {
    WorkingDirectory directory;
    const Table ragged{{"Warehouse inventory and retail prices for the current reporting period"},
                       {"Item", "Units", "Rate"},
                       {"Tape", "13", "4.50"},
                       {"Paper", "", "14.00"},
                       {"Pens", "5", "6.00"}};
    const Table rates{{"Alpha", "0,01"}, {"Beta", "10,20"}, {"Gamma", "3,00"}};
    std::unique_ptr<cairo_surface_t, decltype(&cairo_surface_destroy)> surface(
        cairo_pdf_surface_create("pages.pdf", 500, 340), cairo_surface_destroy);
    std::unique_ptr<cairo_t, decltype(&cairo_destroy)> context(cairo_create(surface.get()),
                                                               cairo_destroy);
    auto* cr = context.get();
    cairo_show_page(cr);
    draw_rows(cr, ragged, Rules::None, Layout::Spanning);
    cairo_save(cr);
    cairo_translate(cr, 0, 170);
    draw_rows(cr, rates);
    cairo_restore(cr);
    cairo_show_page(cr);
    draw_rows(cr, amounts, Rules::Full);
    cairo_save(cr);
    cairo_translate(cr, 0, 170);
    draw_rows(cr, rates); // Ruled pages must not add a second, virtual group.
    cairo_restore(cr);
    cairo_show_page(cr);
    draw_rows(cr, {{"Not a table"}});
    cairo_show_page(cr);
    draw_rows(cr, amounts);
    cairo_save(cr);
    cairo_translate(cr, 0, 170);
    draw_rows(cr, {{"Outside"}});
    cairo_restore(cr);
    cairo_show_page(cr);
    cairo_surface_finish(surface.get());
    ASSERT_EQ(cairo_status(cr), CAIRO_STATUS_SUCCESS);
    ASSERT_EQ(cairo_surface_status(surface.get()), CAIRO_STATUS_SUCCESS);
    const json expected = {{{"page", 1}, {"table", ragged}},
                           {{"page", 1}, {"table", rates}},
                           {{"page", 2}, {"table", amounts}},
                           {{"page", 3}, {"table", amounts}}};
    for (auto mode : {TextMode::automatic, TextMode::native}) {
        std::vector<PageMetrics> pages;
        const auto result = measure_pdf("pages.pdf", 4, pages, mode, Borderless::enabled);
        ASSERT_EQ(pages.size(), 5u);
        EXPECT_EQ(serialized(result), expected);
        EXPECT_EQ(serialized(
                      parsing::process_pdf::process_pdf("pages.pdf", 1, mode, Borderless::enabled)),
                  expected);
        EXPECT_FALSE(result[0].kept);
        ASSERT_TRUE(pages[0].text_layer);
        EXPECT_EQ(pages[0].text_layer->page.quality(), WordQuality::absent);
        EXPECT_FALSE(result[3].kept);
        EXPECT_EQ(pages[1].no_mapped_words, 1u);
        EXPECT_EQ(pages[1].native_cells, 18u);
        EXPECT_FALSE(pages[2].grid_decision.borderless);
        EXPECT_EQ(result[4].stats.omitted_words, 1u);
        for (auto index : {1, 4}) {
            const auto& page = pages[index];
            EXPECT_TRUE(page.grid_decision.borderless);
            ASSERT_TRUE(page.text_layer);
            EXPECT_EQ(page.mapped_words, page.text_layer->assigned.usable);
            EXPECT_EQ(page.ocr_calls, 0u);
            EXPECT_EQ(page.stage_ms.reading, 0);
            EXPECT_TRUE(page.coverage.empty());
        }
    }
    const auto traced =
        parsing::debug::trace_pdf("pages.pdf", nullptr, TextMode::automatic, Borderless::enabled);
    EXPECT_EQ(serialized(traced), expected);
    auto report = json::parse(std::ifstream("output/debug/pages/report.json"));
    const auto& page = report.at("pages").at(1);
    EXPECT_EQ(page.at("gridMethod"), "borderless");
    EXPECT_EQ(page.at("textSource"), "native");
    EXPECT_EQ(page.at("retainedPage"), 1);
    const auto& cells = page.at("tables").at(0).at("cells");
    EXPECT_EQ(cells.at(0).at("colspan"), 3);
    EXPECT_EQ(cells.at(8).at("finalText"), "");
    EXPECT_EQ(cells.at(8).at("exportPosition"), json::array({3, 1}));
    for (const auto& cell : cells) EXPECT_TRUE(cell.at("attempts").empty());
}

TEST(BorderlessCorpus, SkipsSuspiciousTextAndChangedFrames) {
    WorkingDirectory directory;
    auto suspect = amounts;
    suspect.front().front() = "\xef\xbf\xbd";
    text_pdf("broken.pdf", suspect);
    std::vector<PageMetrics> pages;
    const auto broken = measure_pdf("broken.pdf", 1, pages, TextMode::native, Borderless::enabled);
    EXPECT_FALSE(broken.at(0).kept);
    ASSERT_TRUE(pages.at(0).text_layer);
    EXPECT_EQ(pages.front().text_layer->page.quality(), WordQuality::suspicious);
    text_pdf("plain.pdf", amounts);
    ASSERT_EQ(parsing::io::run_process("qpdf", {"plain.pdf", "--rotate=180", "rotated.pdf"},
                                       parsing::io::ExecutableLookup::SearchPath, "start", "wait"),
              0);
    const auto rotated =
        measure_pdf("rotated.pdf", 1, pages, TextMode::automatic, Borderless::enabled);
    EXPECT_FALSE(rotated.at(0).kept);
    EXPECT_FALSE(pages.at(0).text_layer);
    EXPECT_THROW((void)parsing::debug::trace_pdf("plain.pdf", nullptr, TextMode::native,
                                                 static_cast<Borderless>(-1)),
                 std::invalid_argument);
    EXPECT_FALSE(std::filesystem::exists("output"));
}
} // namespace
