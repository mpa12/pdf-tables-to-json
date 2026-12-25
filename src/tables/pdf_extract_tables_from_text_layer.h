#pragma once
#include "image/line_detection.h"
#include <opencv2/imgproc.hpp>
#include <poppler/cpp/poppler-image.h>
#include <poppler/cpp/poppler-page-renderer.h>
#include <poppler/cpp/poppler-document.h>
#include <poppler/cpp/poppler-page.h>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>
#include <unistd.h>

namespace parsing::tables_to_json {
namespace fs = std::filesystem;
struct Word {
    double left, top, right, bottom;
    std::string text;
};
struct TextLine {
    double center, height;
    std::vector<Word> words;
};
using Table = std::vector<std::vector<std::string>>;
std::vector<TextLine> make_lines(std::vector<Word> words);
constexpr double render_dpi = 300.0;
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
std::vector<double> grid_edges(std::vector<double> edges);
std::string cell_text(std::vector<Word> words);
void remove_crossing_scratches(cv::Mat& mask, double scale);
void restore_rule_junctions(cv::Mat& mask, const cv::Mat& image,
                            const line_detection::Result& detected, double scale);
struct ExtractionStats {
    size_t omitted_words = 0;
};
using Grid = std::vector<std::vector<GridCell>>;
// The mask is repaired in place. Cell bounds and words are in PDF points.
Grid reconstruct_grid(const cv::Mat& image, const line_detection::Result& detected, cv::Mat& mask,
                      double dpi);
void assign_words(Grid& groups, const std::vector<Word>& words, ExtractionStats* stats = nullptr);
std::vector<Table> export_grid(Grid groups);
std::vector<Word> page_words(poppler::page& page);
std::vector<Table> extract_tables(const std::vector<Word>& words, const cv::Mat& image,
                                  double dpi = render_dpi, ExtractionStats* stats = nullptr);
std::vector<Table> extract_page(poppler::page& page, ExtractionStats* stats = nullptr,
                                bool* has_text = nullptr);
std::string json_string(const std::string& value);
void write_table(std::ostream& out, int page, const Table& table);
void process_pdf(const fs::path& input);
} // namespace parsing::tables_to_json
