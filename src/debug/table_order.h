#pragma once
#include "tables/table_structure.h"

namespace parsing::debug {
// Page-local non-owning view shared by geometry, recognition and reporting.
struct OrderedTable {
    size_t group = 0;
    cv::Rect2d bounds;
    std::vector<const tables_to_json::GridCell*> cells;
    size_t rows = 0, columns = 0;
    std::optional<tables_to_json::Confidence> confidence;
};
[[nodiscard]] std::vector<OrderedTable>
ordered_tables(const tables_to_json::Grid& grid,
               const tables_to_json::GroupConfidence& confidence = {});
[[nodiscard]] std::string cell_id(const OrderedTable& table, size_t index);
} // namespace parsing::debug
