#include "support/borderless_pdf.h"
#include "support/working_directory.h"
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>
#include <poppler/cpp/poppler-document.h>
#include <iostream>
#include <memory>
#include <sstream>

namespace {
using namespace parsing::tables_to_json;
using namespace test_support;

TEST(BorderlessCorpus, NativePdfToExactJson) {
    WorkingDirectory directory;
    int tp = 0, fp = 0, fn = 0;
    auto check = [&](const char* path, const Table& rows, bool positive, Rules rules = Rules::None,
                     double scale = 1.) {
        SCOPED_TRACE(path);
        text_pdf(path, rows, rules, scale);
        std::unique_ptr<poppler::document> doc(poppler::document::load_from_file(path));
        ASSERT_TRUE(doc);
        std::unique_ptr<poppler::page> page(doc->create_page(0));
        ASSERT_TRUE(page);
        const auto words = page_words(*page);
        if (!rows.empty()) {
            ASSERT_FALSE(words.empty());
        }
        auto tables = export_grid(experimental::borderless(words, {}));
        bool found = false;
        for (const auto& table : tables) {
            std::ostringstream out;
            write_table(out, 1, table);
            const nlohmann::json expected = {{"page", 1}, {"table", rows}};
            if (positive && !found && nlohmann::json::parse(out.str()) == expected) {
                found = true;
                ++tp;
            } else {
                ++fp;
                ADD_FAILURE() << out.str();
            }
        }
        if (positive && !found) ++fn;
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
    // Deliberately include positive examples outside the conservative acceptance criteria.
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
    std::cout << "TP=" << tp << " FP=" << fp << " FN=" << fn << '\n';
    EXPECT_EQ(tp, 7);
    EXPECT_EQ(fp, 0);
    EXPECT_EQ(fn, 2);
}
} // namespace
