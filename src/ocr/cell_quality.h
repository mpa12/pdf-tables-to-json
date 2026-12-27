#pragma once
#include "ocr/cell_layout.h"
#include <cstddef>
#include <string>
#include <vector>

namespace parsing::text_layer_pdf {
enum class Preparation { Cleaned, Gray, Otsu, Corrected };
struct Reading {
    cv::Rect box; // Cell-relative pixels in the original resolution.
    std::string text;
    float confidence;
    std::vector<cv::Rect> symbols{}; // Only populated for paired artifact retries.
};
struct Candidate {
    tesseract::PageSegMode mode;
    Preparation preparation;
    std::vector<Reading> words;
    std::string text;
    size_t characters = 0;
    double coverage = 0;
    double score = 0;
    bool doubtful = false;
    size_t attempts = 1;
    cv::Rect source{}; // Unpadded source rectangle relative to the cell.
    bool below_confidence = false;
};
constexpr size_t max_attempts = 3;
void evaluate(Candidate& result, const CellLayout& layout, int dpi);
// Compare literal OCR text before clipping. A rejected first reading still has its raw text;
// only a nonempty, accepted retry can change it. Confidence alone is not a text change.
[[nodiscard]] inline bool retry_changed_reading(const Candidate& first, const Candidate& winner) {
    return winner.preparation != Preparation::Cleaned && !winner.below_confidence &&
           !winner.text.empty() && winner.text != first.text;
}
// Returns an index into a nonempty first-pass + retries sequence.
[[nodiscard]] size_t select_candidate(const std::vector<Candidate>& candidates);
} // namespace parsing::text_layer_pdf
