#include "tables/pdf_extract_tables_from_text_layer.h"
#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <poppler/cpp/poppler-document.h>
#include <memory>
#include <stdexcept>

using namespace parsing::tables_to_json;

#ifndef TABLES_REGRESSION_PDF
#define TABLES_REGRESSION_PDF ""
#endif
#ifndef TABLES_REGRESSION_V2_PDF
#define TABLES_REGRESSION_V2_PDF ""
#endif

namespace {
std::vector<Table> page_tables(poppler::document& document, int index) {
    std::unique_ptr<poppler::page> page(document.create_page(index));
    if (!page) throw std::runtime_error("Cannot open regression page " + std::to_string(index));
    return extract_page(*page);
}

// Read-only tests of specific text-layer PDFs, not arbitrary input scans.
// An unconfigured path skips; a configured but invalid fixture remains a failure.
TEST(TablesRegression, Original) {
    const fs::path fixture = TABLES_REGRESSION_PDF;
    if (fixture.empty()) GTEST_SKIP() << "Set TABLES_REGRESSION_PDF to the matching text-layer PDF";
    ASSERT_TRUE(fs::is_regular_file(fixture)) << fixture;
    std::unique_ptr<poppler::document> document(
        poppler::document::load_from_file(fixture.string()));
    ASSERT_NE(document, nullptr);
    ASSERT_GE(document->pages(), 4);
    const auto page2 = page_tables(*document, 1);
    EXPECT_THAT(page2, testing::Contains(testing::Contains(std::vector<std::string>{
                           "", "Налог на добавленную стоимость по\nприобретенным ценностям", "1220",
                           "2 619", "3493", "2261"})))
        << "Real page 2 has no scratch-created empty cell after 1220";
    EXPECT_THAT(page2, testing::Contains(testing::Contains(
                           std::vector<std::string>{"", "Дебиторская задолженность", "1230",
                                                    "2 843 795", "1 431 659", "1 757 142"})))
        << "Real page 2 preserves the complete 1230 row";
    EXPECT_THAT(page_tables(*document, 3),
                testing::Contains(testing::Contains(std::vector<std::string>{
                    "", "Отложенные налоговые обязательства", "1420", "660", "32", "6970"})))
        << "Real page 4 preserves the complete 1420 row";
}

TEST(TablesRegression, V2) {
    const fs::path fixture = TABLES_REGRESSION_V2_PDF;
    if (fixture.empty())
        GTEST_SKIP() << "Set TABLES_REGRESSION_V2_PDF to the matching text-layer PDF";
    ASSERT_TRUE(fs::is_regular_file(fixture)) << fixture;
    std::unique_ptr<poppler::document> document(
        poppler::document::load_from_file(fixture.string()));
    ASSERT_NE(document, nullptr);
    ASSERT_GE(document->pages(), 2);
    EXPECT_THAT(page_tables(*document, 1),
                testing::Contains(testing::Contains(std::vector<std::string>{
                    "4.1114,\n240-2", "Запасы\nсырье, материалы и другие аналогичные ценности",
                    "1210", "15 400", "12 368", "13 847"})))
        << "Real v2 page 2 retains 13 847 in the complete 1210 row";
}
} // namespace
