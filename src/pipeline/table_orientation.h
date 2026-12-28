#pragma once
#include "ocr/orientation_probe.h"
#include "ocr/orientation_samples.h"
#include <array>
#include <functional>
#include <optional>
#include <string_view>
#include <vector>

namespace parsing::process_pdf::detail {
inline constexpr size_t min_native_support = 5, min_ocr_votes = 5;

struct NativeOrientation {
    std::optional<image::QuarterTurn> correction;
    std::string_view reason;
    size_t mapped_cells = 0, reliable_cells = 0;
    std::array<size_t, 4> votes{}; // One vote per cell, indexed by clockwise correction / 90.
};

struct NativeSample {
    size_t cell; // Physical index in the supplied group, including on abstention.
    std::optional<image::QuarterTurn> correction;
};

// Aligned, border-cleaned page images at default DPI; word boxes in PDF points.
// Pass a single physical group before normalization and final coverage assessment.
[[nodiscard]] NativeOrientation
native_orientation(const std::vector<tables_to_json::GridCell>& group, const cv::Mat& gray,
                   const cv::Mat& binary, bool adaptive,
                   std::vector<NativeSample>* samples = nullptr);

enum class OrientationMethod { native, ocr, skipped };
struct TableOrientation {
    std::optional<image::QuarterTurn> correction; // Identity confirms upright; absent is unknown.
    OrientationMethod method = OrientationMethod::ocr;
    std::string_view reason = "noSamples";
    size_t samples = 0, reliable_votes = 0; // Mapped cells or probed cells, never both.
    std::array<size_t, 4> votes{};          // Clockwise correction / 90.
    double agreement = 0; // Largest share of reliable votes, or zero without votes.
    size_t probe_calls = 0;
};

// Optional private evidence, replaced for each group. No pixels or document text.
struct OrientationTrace {
    struct Probe {
        text_layer_pdf::OrientationSample sample;
        text_layer_pdf::OrientationProbe probe;
    };
    std::string_view native_reason;
    std::vector<NativeSample> native;
    std::vector<Probe> probes;
};

// Same frame and group as native_orientation. The worker stays lazy on native consensus.
[[nodiscard]] TableOrientation table_orientation(const std::vector<tables_to_json::GridCell>& group,
                                                 const cv::Mat& gray, const cv::Mat& binary,
                                                 bool adaptive, text_layer_pdf::WorkerOcr& worker,
                                                 OrientationTrace* trace = nullptr);

using ProbeCell =
    std::function<text_layer_pdf::OrientationProbe(const text_layer_pdf::OrientationSample&)>;
[[nodiscard]] TableOrientation
ocr_orientation(const std::vector<text_layer_pdf::OrientationSample>& samples,
                const ProbeCell& probe);
} // namespace parsing::process_pdf::detail
