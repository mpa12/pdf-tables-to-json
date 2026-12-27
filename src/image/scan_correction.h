#pragma once
#include "image/scan_artifacts.h"
#include "pdf/pdf_deskew.h"
#include <optional>

namespace parsing::scan_artifacts {
// Estimate once before deskew or border erasure. Owns only local gain profiles,
// not the source pixels, so the caller can release or reuse the original page.
class Correction {
  public:
    Correction(const cv::Mat& source, const std::vector<Band>& bands, int dpi);

    // Owned crop, clipped to the supplied CV_8UC1 page. For an already aligned
    // (possibly border-cleaned) page, pass the winning source-to-page transform.
    [[nodiscard]] cv::Mat apply(const cv::Mat& page, cv::Rect region,
                                const std::optional<rotate_pdf::Rotation>& transform = {}) const;

  private:
    struct Strip {
        cv::Rect bounds;
        Orientation orientation;
        std::vector<double> gain;
    };
    std::vector<Strip> strips_;
};
} // namespace parsing::scan_artifacts
