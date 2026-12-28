#pragma once
#include "tables/table_structure.h"
#include "pipeline/table_orientation.h"
#include <filesystem>
#include <cstddef>
#include <iosfwd>
#include <optional>
#include <string_view>
#include <vector>

namespace parsing::process_pdf {
namespace fs = std::filesystem;
struct PageResult {
    bool kept = false;
    std::vector<tables_to_json::Table> tables;
    tables_to_json::ExtractionStats stats;
};
using ProcessingResult = std::vector<PageResult>;
// Native keeps only the original PDF words, even on a scan or a partial text layer.
enum class TextMode { automatic, native };
// Opt in to a native-only fallback on rejected, untransformed pages.
enum class Borderless { disabled, enabled };
// Results retain source order, including unselected pages. Does not publish output.
[[nodiscard]] ProcessingResult process_pdf(const fs::path& input, size_t workers = 2,
                                           TextMode mode = TextMode::automatic,
                                           Borderless borderless = Borderless::disabled);
// Counts describe PDF words, not ink or the completeness of a table.
enum class WordQuality { absent, potentially_usable, suspicious };
struct WordEvidence : tables_to_json::WordFilterCounts {
    size_t usable = 0, invalid_utf8 = 0, replacement = 0, outside_page = 0;
    size_t duplicates = 0, overlaps = 0;
    [[nodiscard]] WordQuality quality() const noexcept;
};
struct TextLayerEvidence {
    WordEvidence page, assigned;
};
enum class Coverage {
    reliable_native,
    confirmed_empty,
    missing_text,
    incomplete,
    invalid_words,
    uncertain
};
struct CellCoverage {
    Coverage state;
    std::string_view reason;  // Static diagnostic label, never document text.
    bool ink_covered = false; // Original ink test, independent of PDF word quality.
};
struct TableCoverage {
    size_t group; // Physical grid group, not export order. Empty groups are omitted.
    std::vector<CellCoverage> cells; // Indexed exactly like grid[group], including spans.
    [[nodiscard]] size_t count(Coverage state) const;
};
struct GridDecision {
    bool lightweight = false;
    std::string_view fallback; // Static reason; empty on success or when the shortcut is disabled.
    bool borderless = false;   // Accepted virtual cells, not a ruled grid.
};
struct OrientationMetrics {
    size_t group;      // Physical grid group, not export order.
    cv::Rect2d bounds; // Aligned page points, before any table correction.
    detail::TableOrientation decision;
    double milliseconds; // Decision only, included in the coverage stage.
};
struct PageMetrics {
    TextMode text_mode = TextMode::automatic;
    GridDecision grid_decision;
    struct StageTimes {
        double render = 0, grid = 0, words = 0, coverage = 0, reading = 0, export_cells = 0;
    } stage_ms;
    size_t mapped_words = 0;       // Before coverage or replacement.
    size_t accepted_ocr_cells = 0; // At least one word after clipping, before export.
    double milliseconds = 0;
    size_t ocr_calls = 0;
    size_t skipped_empty = 0;
    size_t native_cells = 0;
    size_t ocr_retries = 0;
    size_t retried_cells = 0;
    std::vector<tables_to_json::Structure> components;
    bool adaptive = false;
    size_t detected_cells = 0;        // Reconstructed grid before export.
    size_t recovered_pale_cells = 0;  // Successful ink recovery before OCR.
    size_t recognized_pale_cells = 0; // Accepted pale OCR, including adaptive regions.
    size_t changed_retry_cells = 0;
    // Native mode or virtual cells. Neither count proves that the cell has missing content.
    size_t no_mapped_words = 0;                   // Cells without a usable PDF word box.
    size_t replacement_cells = 0;                 // Cells containing U+FFFD, preserved as supplied.
    std::optional<TextLayerEvidence> text_layer;  // Unset when no PDF words were read for analysis.
    std::vector<TableCoverage> coverage;          // Automatic mode only, before OCR or export.
    std::vector<OrientationMetrics> orientations; // Same physical groups as coverage.
    size_t probe_calls = 0; // Excluded from ocr_calls and all cell/retry counts.
};
// Optional diagnostics, indexed by source page. Never serialized by write_result.
[[nodiscard]] ProcessingResult measure_pdf(const fs::path& input, size_t workers,
                                           std::vector<PageMetrics>& pages,
                                           TextMode mode = TextMode::automatic,
                                           Borderless borderless = Borderless::disabled);
void write_result(std::ostream& out, const ProcessingResult& result);
} // namespace parsing::process_pdf
