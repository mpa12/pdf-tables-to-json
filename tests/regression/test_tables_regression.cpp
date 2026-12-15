#include "tables/tables_to_json.h"

using namespace parsing::tables_to_json;

namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

std::vector<Table> page_tables(poppler::document& document, int index) {
    std::unique_ptr<poppler::page> page(document.create_page(index));
    require(page != nullptr, "Open regression page");
    return extract_page(*page);
}

bool has_row(const std::vector<Table>& tables, const std::vector<std::string>& expected) {
    for (const auto& table : tables)
        for (const auto& row : table)
            if (row == expected) return true;
    return false;
}
} // namespace

// Read-only tests of specific text-layer PDFs, not arbitrary input scans.
// CTest passes an empty path when the corresponding cache entry is unconfigured.
int main(int argc, char** argv) {
    try {
        require(argc == 3, "Usage: test_tables_regression <original|v2> <fixture-path>");
        const std::string variant = argv[1];
        require(variant == "original" || variant == "v2", "Unknown regression variant");
        if (std::string(argv[2]).empty()) {
            std::cout << "SKIP: " << variant << " text-layer fixture is not configured; set "
                      << (variant == "original" ? "TABLES_REGRESSION_PDF"
                                                : "TABLES_REGRESSION_V2_PDF")
                      << " to the matching regression PDF\n";
            return 77;
        }
        if (!fs::is_regular_file(argv[2]))
            throw std::runtime_error(std::string("Configured fixture is not a regular file: ") +
                                     argv[2]);
        std::unique_ptr<poppler::document> document(poppler::document::load_from_file(argv[2]));
        require(document != nullptr, "Open configured regression PDF");
        if (variant == "original") {
            require(document->pages() >= 4, "Original regression PDF requires at least four pages");
            const auto page2 = page_tables(*document, 1);
            require(
                has_row(page2, {"", "Налог на добавленную стоимость по\nприобретенным ценностям",
                                "1220", "2 619", "3493", "2261"}),
                "Real page 2 has no scratch-created empty cell after 1220");
            require(has_row(page2, {"", "Дебиторская задолженность", "1230", "2 843 795",
                                    "1 431 659", "1 757 142"}),
                    "Real page 2 preserves the complete 1230 row");
            require(has_row(page_tables(*document, 3), {"", "Отложенные налоговые обязательства",
                                                        "1420", "660", "32", "6970"}),
                    "Real page 4 preserves the complete 1420 row");
        } else {
            require(document->pages() >= 2, "V2 regression PDF requires at least two pages");
            require(
                has_row(page_tables(*document, 1),
                        {"4.1114,\n240-2", "Запасы\nсырье, материалы и другие аналогичные ценности",
                         "1210", "15 400", "12 368", "13 847"}),
                "Real v2 page 2 retains 13 847 in the complete 1210 row");
        }
        std::cout << variant << " table regression passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Table regression failed: " << error.what() << '\n';
        return 1;
    }
}
