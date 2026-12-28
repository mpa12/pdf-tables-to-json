#pragma once
#include "ocr/cell_quality.h"
#include "ocr/text_axis.h"
#include <array>
#include <functional>
#include <optional>

namespace parsing::text_layer_pdf {
class WorkerOcr;

enum class ProbeReason { Empty, Weak, Symmetric, Ambiguous, Decisive };
struct OrientationProbe {
    std::optional<image::QuarterTurn> correction;
    ProbeReason reason = ProbeReason::Empty;
    size_t calls = 0;
    // Indexed by clockwise degrees / 90. Missing means no OCR call, not a score of zero.
    std::array<std::optional<double>, 4> scores{};
};

// Pass the aligned, border-cleaned grayscale interior (gray(sample.crop)), not a page.
// The result retains neither pixels nor OCR text. Use only the calling worker's engine.
[[nodiscard]] OrientationProbe probe_orientation(const cv::Mat& gray_crop, TextAxis axis,
                                                 WorkerOcr& worker, int image_dpi);

namespace detail {
[[nodiscard]] cv::Mat prepare_probe(const cv::Mat& crop, int image_dpi);
// Read one already turned, padded crop. No layout means no recognition attempt.
[[nodiscard]] std::optional<Candidate> read_probe(const cv::Mat& pixels, WorkerOcr& worker,
                                                  int image_dpi);
using ReadTurn = std::function<std::optional<Candidate>(image::QuarterTurn)>;
[[nodiscard]] OrientationProbe compare_turns(TextAxis axis, const ReadTurn& read);
} // namespace detail
} // namespace parsing::text_layer_pdf
