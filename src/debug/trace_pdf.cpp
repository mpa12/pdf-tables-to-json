#include "debug/trace_pdf.h"
#include "debug/page_trace.h"
#include "debug/final_pdf.h"
#include "debug/report.h"
#include "debug/geometry_pdf.h"
#include "debug/ocr_pdf.h"
#include "debug/stage_pdf.h"
#include "image/scan_artifacts.h"
#include "image/scan_correction.h"
#include "io/files.h"
#include "pdf/coordinates.h"
#include "pipeline/grid_selection.h"
#include "pipeline/page_processing.h"
#include <stdexcept>
#include <string>

namespace parsing::debug {
namespace {
namespace fs = std::filesystem;

fs::path claim_directory(const fs::path& input) {
    io::require_relative_pdf(input);
    const auto stem = input.stem();
    if (stem.empty() || stem == "." || stem == "..")
        throw std::runtime_error("Invalid debug directory name.");
    const fs::path root = "output/debug";
    for (const auto& parent : {root.parent_path(), root}) {
        if (!fs::create_directory(parent) && !fs::is_directory(fs::symlink_status(parent)))
            throw std::runtime_error("Invalid debug output directory: " + parent.string());
    }
    const auto run = root / stem;
    if (!fs::create_directory(run))
        throw std::runtime_error("Debug directory already exists: " + run.string());
    return run;
}

class TraceWriter final : public PageObserver {
  public:
    TraceWriter(const fs::path& run, process_pdf::TextMode mode)
        : mode_(mode), report_(run), grayscale_(run / "01_grayscale.pdf"),
          artifacts_(run / "01a_detected_artifacts.pdf"), mask_(run / "01b_artifact_mask.pdf"),
          corrected_(run / "01c_corrected_grayscale.pdf"), fixed_(run / "02_binary.pdf"),
          adaptive_(run / "03_adaptive_binary.pdf"), denoised_(run / "04_denoised.pdf"),
          deskew_(run / "05_deskew.pdf"), geometry_(run), ocr_(run),
          final_(run / "19_final_result.pdf") {}

    void grid_selected(int index, const cv::Mat& gray, const GridTrace& trace,
                       const process_pdf::detail::GridSelection& selection) override {
        const auto page = "Page " + std::to_string(index + 1) + " - ";
        const auto selected = selection.decision.borderless ? "selected borderless"
                              : selection.adaptive          ? "selected adaptive"
                                                            : "selected fixed";
        grayscale_.append(gray, page + "grayscale");
        fixed_.append(trace.fixed.binary, page + "fixed, " + selected);
        if (trace.adaptive)
            adaptive_.append(trace.adaptive->binary, page + "adaptive, " + selected);
        else
            adaptive_.skipped(gray.size(), page + "adaptive skipped, " + selected);
        const auto& winner = selection.adaptive ? *trace.adaptive : trace.fixed;
        const bool light = selection.decision.lightweight;
        denoised_.append(winner.denoised, page + selected + (light ? ", denoise skipped" : ""));
        const auto rotation = light          ? "deskew skipped, no rotation"
                              : winner.angle ? std::to_string(*winner.angle) + " degrees"
                                             : "no rotation";
        deskew_.append(winner.deskew, page + selected + ", " + rotation);
        status_ = page + selected + (selection.kept ? ", kept" : ", rejected");
        geometry_.append(trace.aligned, winner, selection.grid, status_);
        page_ = {trace.aligned.size(),       selection.kept,        selection.adaptive,
                 trace.adaptive.has_value(), !winner.after.empty(), winner.angle.value_or(0),
                 winner.confidence,          trace.artifacts};
        artifacts_.append(gray, page + "scan artifacts in red", [&](cairo_t* cr) {
            constexpr auto scale = pdf::points_per_pixel(pdf::default_dpi);
            cairo_scale(cr, scale, scale);
            cairo_set_source_rgba(cr, 1, 0, 0, 0.4);
            for (const auto& band : page_.artifacts)
                for (const auto& span : band.spans)
                    cairo_rectangle(cr, span.x, span.y, span.width, span.height);
            cairo_fill(cr);
        });
        const cv::Rect source({}, gray.size());
        mask_.append(scan_artifacts::mask(page_.artifacts, source),
                     page + "scan artifact mask in white");
        corrected_.append(trace.correction->apply(gray, source),
                          page + "corrected grayscale preview");
        if (!selection.kept || !selection.largest_group()) {
            ocr_.skipped(page_.size, status_ + " - skipped: no cells");
            cells_exported(selection.grid, {}, {}, {});
        } else if (selection.decision.borderless) {
            ocr_.skipped(page_.size, status_ + " - skipped: virtual cells");
        } else if (mode_ == process_pdf::TextMode::native) {
            ocr_.skipped(page_.size, status_ + " - skipped: native mode");
        }
    }

    void borders_ready(const cv::Mat& aligned, const cv::Mat& erase) override {
        ocr_.borders(aligned, erase, status_);
    }

    void orientation_decided(const process_pdf::OrientationMetrics& record,
                             const process_pdf::detail::OrientationTrace& trace,
                             const std::vector<tables_to_json::GridCell>&) override {
        page_.orientations.emplace(record.group, OrientationDetail{record, trace});
    }

    void cells_read(const cv::Mat& cleaned, const tables_to_json::Grid& grid,
                    const CellTraces& cells) override {
        ocr_.append(cleaned, grid, cells, status_, page_.orientations);
    }

    void cells_exported(const tables_to_json::Grid& grid, const CellTraces& cells,
                        const tables_to_json::ExportMap& mapping,
                        const std::vector<tables_to_json::Table>& tables) override {
        draw_final(final_, page_.size, status_, mapping, tables);
        report_.capture(page_, grid, cells, mapping, tables);
    }

    void page_finished(const process_pdf::PageResult& result,
                       const process_pdf::PageMetrics& metrics) override {
        report_.append(result, metrics);
    }

    void publish(const fs::path& input, const process_pdf::ProcessingResult& result) {
        const auto count = static_cast<int>(result.size());
        for (auto* stage : {&grayscale_, &artifacts_, &mask_, &corrected_, &fixed_, &adaptive_,
                            &denoised_, &deskew_})
            stage->publish(count);
        geometry_.publish(count);
        ocr_.publish(count);
        final_.publish(count);
        report_.publish(input, result);
    }

  private:
    const process_pdf::TextMode mode_;
    Report report_;
    PageInfo page_{};
    StagePdf grayscale_, artifacts_, mask_, corrected_, fixed_, adaptive_, denoised_, deskew_;
    GeometryPdf geometry_;
    OcrPdf ocr_;
    StagePdf final_;
    std::string status_;
};
} // namespace

process_pdf::ProcessingResult trace_pdf(const std::filesystem::path& input,
                                        std::vector<process_pdf::PageMetrics>* metrics,
                                        const process_pdf::TextMode mode,
                                        process_pdf::Borderless borderless) {
    process_pdf::detail::validate_options(mode, borderless);
    TraceWriter writer(claim_directory(input), mode);
    std::vector<process_pdf::PageMetrics> local;
    auto& pages = metrics ? *metrics : local;
    auto result =
        process_pdf::detail::process_with_observer(input, writer, &pages, mode, borderless);
    writer.publish(input, result);
    return result;
}
} // namespace parsing::debug
