#pragma once
#include "pdf/coordinates.h"
#include "image/line_detection.h"
#include "image/quarter_turn.h"
#include <opencv2/core.hpp>
#include <poppler/cpp/poppler-page.h>
#include <cstddef>
#include <filesystem>
#include <iosfwd>
#include <optional>
#include <string>
#include <vector>

namespace parsing::tables_to_json {
namespace fs = std::filesystem;
struct Word {
    double left, top, right, bottom;
    std::string text;
    // Evidence about the original render, even when the box is mapped to a table frame.
    std::optional<image::QuarterTurn> native_correction{};
};
struct TextLine {
    double center, height;
    std::vector<Word> words;
};
using Table = std::vector<std::vector<std::string>>;
[[nodiscard]] std::vector<TextLine> make_lines(std::vector<Word> words);
constexpr double render_dpi = pdf::default_dpi;
constexpr double grid_tolerance = 2.0; // PDF points; joins opposite rule edges.
struct CellRange {
    size_t row, column, rowspan, colspan;
};
struct GridCell {
    cv::Rect2d bounds;
    cv::Rect interior; // Pixel bounds of the enclosed contour, before grid snapping.
    std::vector<Word> words;
    std::optional<CellRange> range{}; // Zero-based and local to the enclosing contour.
    cv::Rect ocr_bounds{}; // Selected source crop in page pixels; empty if not recognized.
};
void index_cells(std::vector<GridCell>& group);
[[nodiscard]] std::vector<double> grid_edges(std::vector<double> edges);
[[nodiscard]] std::string cell_text(std::vector<Word> words);
// Repair the geometry mask in place. Scale is PDF points per pixel.
void remove_crossing_scratches(cv::Mat& mask, double scale);
void restore_rule_junctions(cv::Mat& mask, const cv::Mat& image,
                            const line_detection::Result& detected, double scale);
struct ExtractionStats {
    size_t omitted_words = 0;
};
using Grid = std::vector<std::vector<GridCell>>;
// The mask is repaired in place. Cell bounds and words are in PDF points.
[[nodiscard]] Grid reconstruct_grid(const cv::Mat& image, const line_detection::Result& detected,
                                    cv::Mat& mask, double dpi);
void assign_words(Grid& groups, const std::vector<Word>& words, ExtractionStats* stats = nullptr);
[[nodiscard]] std::vector<Table> export_grid(Grid groups);
// Parallel to the exported tables and ragged rows, not the logical ranges.
// This overload consumes the words but leaves the caller's grid cells in place.
struct ExportedGroup {
    size_t group;
    std::vector<std::vector<const GridCell*>> rows;
};
using ExportMap = std::vector<ExportedGroup>;
[[nodiscard]] std::vector<Table> export_grid(Grid& groups, ExportMap& mapping);
struct WordFilterCounts {
    size_t blank = 0, invalid_boxes = 0;
};
[[nodiscard]] bool keep_page_word(const Word& word, WordFilterCounts* dropped = nullptr);
[[nodiscard]] std::vector<Word> page_words(poppler::page& page,
                                           WordFilterCounts* dropped = nullptr);
[[nodiscard]] std::vector<Table> extract_tables(const std::vector<Word>& words,
                                                const cv::Mat& image, double dpi = render_dpi,
                                                ExtractionStats* stats = nullptr);
[[nodiscard]] std::vector<Table> extract_page(poppler::page& page, ExtractionStats* stats = nullptr,
                                              bool* has_text = nullptr);
[[nodiscard]] std::string json_string(const std::string& value);
void write_table(std::ostream& out, int page, const Table& table);
void process_pdf(const fs::path& input);
} // namespace parsing::tables_to_json
