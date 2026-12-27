#pragma once
#include "pipeline/pdf_extract_tables.h"

namespace parsing::debug {
// Run extraction with a single worker, publishing diagnostics in output/debug/<stem>.
process_pdf::ProcessingResult
trace_pdf(const std::filesystem::path& input,
          std::vector<process_pdf::PageMetrics>* metrics = nullptr,
          process_pdf::TextMode mode = process_pdf::TextMode::automatic,
          process_pdf::Borderless borderless = process_pdf::Borderless::disabled);
} // namespace parsing::debug
