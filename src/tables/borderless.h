#pragma once
#include "tables/pdf_extract_tables_from_text_layer.h"

namespace parsing::tables_to_json::experimental {
// Pass a populated ruled grid in native PDF points. Return the combined grid.
Grid borderless(std::vector<Word> words, Grid ruled);
} // namespace parsing::tables_to_json::experimental
