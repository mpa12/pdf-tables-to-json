#pragma once
#include "ocr/cell_quality.h"

namespace parsing::text_layer_pdf {
// Cell-local bounds of interior glyph strokes near changed pixels.
[[nodiscard]] std::vector<cv::Rect> artifact_evidence(const CellLayout& layout, const cv::Mat& gray,
                                                      const cv::Mat& corrected, int dpi);

struct ArtifactChoice {
    size_t chosen;
    const char* decision;
};
// independent refers to the actual gray and corrected inputs sent to OCR.
[[nodiscard]] ArtifactChoice select_artifact(const std::vector<Candidate>& candidates,
                                             const std::vector<cv::Rect>& evidence,
                                             bool independent);
} // namespace parsing::text_layer_pdf
