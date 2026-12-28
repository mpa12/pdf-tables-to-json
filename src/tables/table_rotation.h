#pragma once
#include "image/quarter_turn.h"
#include "tables/pdf_extract_tables_from_text_layer.h"

namespace parsing::tables_to_json {
// A local working copy. Physical identity is (group, i): cells[i] corresponds
// to source[group][i] even after reindexing. Keep both vectors in physical order.
struct TableFrame {
    size_t group;
    cv::Rect2d source_bounds; // Aligned page points, before clipping or correction.
    cv::Rect crop;            // Aligned page pixels.
    image::QuarterTurn correction;
    double scale; // Points per pixel.
    cv::Mat binary, gray;
    std::vector<GridCell> cells;

    [[nodiscard]] cv::Rect page_rect(cv::Rect local) const;    // OCR pixels; empty stays empty.
    [[nodiscard]] cv::Rect2d page_box(cv::Rect2d local) const; // PDF points.
};

// Assign page words once before calling. The cleaned images must share a frame.
// Identity returns shared, read-only views. Other turns own only the turned crops.
[[nodiscard]] TableFrame rotate_table(const Grid& source, size_t group, const cv::Mat& binary,
                                      const cv::Mat& gray, image::QuarterTurn correction,
                                      double dpi = render_dpi);

// Export corrected and untouched groups together in source page order. Consumes
// words from the selected groups. Mapping refers only to the original source cells.
[[nodiscard]] std::vector<Table> export_with_frames(Grid& source, std::vector<TableFrame>& frames,
                                                    ExportMap* mapping = nullptr);
} // namespace parsing::tables_to_json
