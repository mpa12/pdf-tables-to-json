#pragma once
#include "tables/pdf_extract_tables_from_text_layer.h"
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
void write_result(std::ostream& out, const ProcessingResult& result);
} // namespace parsing::process_pdf
