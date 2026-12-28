#pragma once
#include "pipeline/pdf_extract_tables.h"
#include "pipeline/grid_selection.h"
#include "tables/table_rotation.h"
#include "debug/page_trace.h"
#include <poppler/cpp/poppler-document.h>
#include <opencv2/core.hpp>
#include <memory>
#include <mutex>
#include <vector>

namespace parsing::text_layer_pdf {
class WorkerOcr;
}

namespace parsing::process_pdf::detail {
// Workers share this reader, never a Poppler page or a borrowed pixel view.
class DocumentReader {
  public:
    explicit DocumentReader(const fs::path& input);
    [[nodiscard]] int page_count();
    [[nodiscard]] cv::Mat grayscale(int index, bool* unchanged_frame = nullptr);
    [[nodiscard]] std::vector<tables_to_json::Word>
    words(int index, tables_to_json::WordFilterCounts* dropped = nullptr);

  private:
    std::unique_ptr<poppler::document> document_;
    std::mutex mutex_;
};

// Each extent is in PDF points, in the same frame as the words being assessed.
[[nodiscard]] WordEvidence assess_words(const std::vector<tables_to_json::Word>& words,
                                        cv::Size2d extent,
                                        tables_to_json::WordFilterCounts dropped = {});
[[nodiscard]] WordEvidence assess_assigned_words(const tables_to_json::Grid& grid,
                                                 cv::Size2d extent);

// Align PDF words once, without preparing or changing either page image.
void attach_pdf_words(GridSelection& selection, std::vector<tables_to_json::Word> words,
                      tables_to_json::ExtractionStats& stats);

// Consumes the populated grid's words. Keep the cells in place for the observer.
[[nodiscard]] std::vector<tables_to_json::Table>
export_cells(tables_to_json::Grid& grid, const debug::CellTraces& traces = {},
             debug::PageObserver* observer = nullptr,
             std::vector<tables_to_json::TableFrame>* frames = nullptr);

// Consumes the grid mask and cleans both aligned page images in place.
void erase_borders(GridSelection& geometry, cv::Mat& gray, PageMetrics* metrics,
                   debug::PageObserver* observer);

[[nodiscard]] CellCoverage assess_cell(const tables_to_json::GridCell& cell, const cv::Mat& gray,
                                       const cv::Mat& binary, bool adaptive);
// Corrected frames, if present, follow physical group order.
[[nodiscard]] std::vector<TableCoverage>
assess_tables(const GridSelection& geometry, const cv::Mat& gray,
              const std::vector<tables_to_json::TableFrame>& frames = {});

void validate_options(TextMode mode, Borderless borderless);
[[nodiscard]] PageResult process_page(DocumentReader& reader, int index,
                                      text_layer_pdf::WorkerOcr& ocr, PageMetrics* metrics,
                                      debug::PageObserver* observer = nullptr,
                                      TextMode mode = TextMode::automatic,
                                      GridPolicy policy = default_grid_policy,
                                      Borderless borderless = Borderless::disabled);
[[nodiscard]] ProcessingResult process_with_observer(const fs::path& input,
                                                     debug::PageObserver& observer,
                                                     std::vector<PageMetrics>* pages = nullptr,
                                                     TextMode mode = TextMode::automatic,
                                                     Borderless borderless = Borderless::disabled);
} // namespace parsing::process_pdf::detail
