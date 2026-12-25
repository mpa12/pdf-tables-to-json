#pragma once
#include "tables/table_structure.h"
#include <filesystem>
#include <cstddef>
#include <iostream>
#include <stdexcept>

namespace parsing::process_pdf {
namespace fs = std::filesystem;
struct PageResult {
    bool kept = false;
    std::vector<tables_to_json::Table> tables;
    tables_to_json::ExtractionStats stats;
};
using ProcessingResult = std::vector<PageResult>;
// Results retain source order, including unselected pages. Does not publish output.
ProcessingResult process_pdf(const fs::path& input, size_t workers = 2);
struct PageMetrics {
    double milliseconds = 0;
    size_t ocr_calls = 0;
    size_t skipped_empty = 0;
    size_t native_cells = 0;
    size_t ocr_retries = 0;
    size_t retried_cells = 0;
    std::vector<tables_to_json::Structure> components;
    bool adaptive = false;
};
// Optional diagnostics, indexed by source page. Never serialized by write_result.
ProcessingResult measure_pdf(const fs::path& input, size_t workers,
                             std::vector<PageMetrics>& pages);
void write_result(std::ostream& out, const ProcessingResult& result);
} // namespace parsing::process_pdf
