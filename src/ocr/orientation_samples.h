#pragma once
#include "ocr/text_axis.h"
#include "tables/pdf_extract_tables_from_text_layer.h"
#include <cstddef>
#include <vector>

namespace parsing::text_layer_pdf {
struct OrientationSample {
    size_t cell;         // Physical index in the supplied group, also valid in TableFrame::cells.
    cv::Rect crop;       // Full interior in the supplied images, not a tight ink box.
    AxisEvidence hint{}; // In this crop's frame, before any correction.
};

// Aligned, border-cleaned CV_8UC1 views. Neither image is modified or retained.
[[nodiscard]] std::vector<OrientationSample>
orientation_samples(const std::vector<tables_to_json::GridCell>& group, const cv::Mat& binary,
                    const cv::Mat& gray, int dpi);

// Exclusive end of the next batch; stop when this equals the number already used.
[[nodiscard]] size_t orientation_batch_end(size_t used, size_t available) noexcept;
} // namespace parsing::text_layer_pdf
