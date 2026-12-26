#pragma once
#include "debug/stage_pdf.h"
#include "tables/pdf_extract_tables_from_text_layer.h"

namespace parsing::debug {
void draw_final(StagePdf& stage, cv::Size size, const std::string& status,
                const tables_to_json::ExportMap& mapping,
                const std::vector<tables_to_json::Table>& tables);
} // namespace parsing::debug
