#pragma once
#include "ocr/cell_layout.h"
#include <string>

namespace parsing::text_layer_pdf {
enum class Preparation { Cleaned, Gray, Otsu };
struct Reading {
    cv::Rect box; // Cell-relative pixels in the original resolution.
    std::string text;
    float confidence;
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
size_t select_candidate(const std::vector<Candidate>& candidates);
} // namespace parsing::text_layer_pdf
