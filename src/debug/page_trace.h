#pragma once
#include "debug/ocr_trace.h"
#include "image/scan_artifacts.h"
#include "tables/table_structure.h"
#include <unordered_map>
#include <opencv2/core.hpp>
#include <optional>

namespace parsing::scan_artifacts {
class Correction;
}

namespace parsing::process_pdf::detail {
struct GridSelection;
}

namespace parsing::debug {
// Page-local snapshots, independent of the grid returned on early rejection.
struct CandidateTrace {
    cv::Mat binary, denoised, deskew;
    std::optional<double> angle;
    line_detection::Result lines;
    cv::Mat before, after; // Empty after means reconstruction was skipped.
    tables_to_json::GroupConfidence confidence;
};

struct GridTrace {
    cv::Mat aligned; // Selected grayscale frame, shared only until border cleanup.
    CandidateTrace fixed;
    std::optional<CandidateTrace> adaptive;
    std::vector<scan_artifacts::Band> artifacts;
    const scan_artifacts::Correction* correction = nullptr; // Borrowed during grid_selected.
};

// Grid cells stay at stable addresses until export, including cells without a
// logical range or recognition request. Never use iteration order as an ID.
using CellTraces = std::unordered_map<const tables_to_json::GridCell*, CellTrace>;

// Copy only the current page's evidence. Sample indices stay in physical grid order.
struct OrientationDetail {
    process_pdf::OrientationMetrics record;
    process_pdf::detail::OrientationTrace trace;
};
using OrientationDetails = std::unordered_map<size_t, OrientationDetail>;

// Called synchronously by the single tracing worker. All views expire on return.
class PageObserver {
  public:
    virtual ~PageObserver() = default;
    virtual void grid_selected(int index, const cv::Mat& gray, const GridTrace& trace,
                               const process_pdf::detail::GridSelection& selection) = 0;
    // Only automatic mode on ruled tables calls borders_ready and cells_read.
    // Native mode and virtual grids go straight from grid_selected to cells_exported.
    virtual void borders_ready(const cv::Mat& aligned, const cv::Mat& erase) = 0;
    // Once per nonempty ruled group in automatic mode, before any cell recovery.
    // Sample indices refer to the original group in the aligned page frame.
    virtual void orientation_decided(const process_pdf::OrientationMetrics&,
                                     const process_pdf::detail::OrientationTrace&,
                                     const std::vector<tables_to_json::GridCell>&) {}
    virtual void cells_read(const cv::Mat& cleaned, const tables_to_json::Grid& grid,
                            const CellTraces& cells) = 0;
    // The grid geometry and cell addresses survive export; the words have moved.
    virtual void cells_exported(const tables_to_json::Grid&, const CellTraces&,
                                const tables_to_json::ExportMap&,
                                const std::vector<tables_to_json::Table>&) {}
    // Measured runs only, including rejections. Grid pointers have expired.
    virtual void page_finished(const process_pdf::PageResult&, const process_pdf::PageMetrics&) {}
};
} // namespace parsing::debug
