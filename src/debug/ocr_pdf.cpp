#include "debug/ocr_pdf.h"
#include "debug/ocr_labels.h"
#include "debug/metrics.h"
#include "debug/table_order.h"
#include "pdf/coordinates.h"
#include <opencv2/imgproc.hpp>
#include <algorithm>

namespace parsing::debug {
namespace {
void rectangle(cairo_t* cr, const cv::Rect2d& box, double inset) {
    cairo_rectangle(cr, box.x + inset, box.y + inset, box.width - 2 * inset,
                    box.height - 2 * inset);
}

void draw_cell(cairo_t* cr, const cv::Rect2d& box, const std::string& id, const OcrLabel& label) {
    const double inset = std::min({0.7, box.width / 8, box.height / 8});
    rectangle(cr, box, inset);
    label.color.paint(cr, 0.28);
    cairo_fill_preserve(cr);
    (label.alert ? red : label.color).paint(cr);
    cairo_set_line_width(cr, label.alert ? 1.2 : 0.55);
    cairo_stroke(cr);
    const double padding = 2 * inset;
    const cv::Rect2d inner(box.x + padding, box.y + padding, box.width - 2 * padding,
                           box.height - 2 * padding);
    const double band = label.value.empty() ? inner.height : std::min(9., inner.height * 0.34);
    fitted_text(cr, {inner.x, inner.y, inner.width, band}, id + "  " + label.status, 6.5);
    fitted_text(cr, {inner.x, inner.y + band, inner.width, inner.height - band}, label.value, 10);
}

void draw_region(cairo_t* cr, const cv::Rect2d& box, const CellTrace& cell,
                 const std::string& caption) {
    cairo_save(cr);
    if (cell.attempts.empty()) {
        constexpr double dash[]{2, 1.5};
        cairo_set_dash(cr, dash, 2, 0);
        cairo_set_source_rgb(cr, 0.45, 0.48, 0.52);
        rectangle(cr, box, 0.65);
    } else {
        constexpr double scale = pdf::points_per_pixel(pdf::default_dpi);
        const auto& crop = cell.attempts.front().crop;
        blue.paint(cr);
        cairo_rectangle(cr, crop.x * scale, crop.y * scale, crop.width * scale,
                        crop.height * scale);
    }
    cairo_set_line_width(cr, 0.8);
    cairo_stroke(cr);
    cairo_restore(cr);
    const double band = std::min(9., box.height * 0.4);
    fitted_text(cr, {box.x + 1, box.y + 1, box.width - 2, band}, caption, 6);
}

void draw_orientation(cairo_t* cr, const OrientationDetail& detail,
                      const std::vector<tables_to_json::GridCell>& group) {
    const auto& d = detail.record.decision;
    blue.paint(cr);
    cairo_set_line_width(cr, 1.5);
    rectangle(cr, detail.record.bounds, 0);
    cairo_stroke(cr);
    // Samples already index the physical page, like the inverse-mapped attempt crops above.
    const auto mark = [&](size_t index, std::optional<image::QuarterTurn> vote) {
        const auto& box = group.at(index).bounds;
        const auto height = std::min(10., box.height * 0.4);
        const cv::Rect2d band(box.x + 2, box.br().y - height - 2, box.width - 4, height);
        if (band.empty()) return;
        const bool support = vote && vote == d.correction;
        const bool dissent = vote && d.correction && !support;
        const auto color = support ? green : dissent ? red : Color{122, 128, 138};
        color.paint(cr, 0.18);
        rectangle(cr, band, 0);
        cairo_fill_preserve(cr);
        color.paint(cr);
        cairo_set_line_width(cr, 1);
        cairo_stroke(cr);
        std::string label = !vote     ? "abstain"
                            : support ? "+ support"
                            : dissent ? "- dissent"
                                      : "? vote";
        if (vote) label += " " + std::to_string(static_cast<int>(*vote));
        fitted_text(cr, band, label, 6);
    };
    if (d.method == process_pdf::detail::OrientationMethod::native) {
        for (const auto& entry : detail.trace.native) mark(entry.cell, entry.correction);
    } else {
        for (const auto& entry : detail.trace.probes)
            mark(entry.sample.cell, entry.probe.correction);
    }
}
} // namespace

OcrPdf::OcrPdf(const std::filesystem::path& run)
    : removed_(run / "12_removed_borders.pdf"), cleaned_(run / "13_cleaned.pdf"),
      source_(run / "14_text_source.pdf"), regions_(run / "15_ocr_regions.pdf"),
      artifacts_(run / "15a_artifact_ocr_regions.pdf"), first_(run / "16_ocr_result.pdf"),
      confidence_(run / "17_ocr_confidence.pdf"), retries_(run / "18_ocr_retries.pdf") {}

void OcrPdf::skipped(cv::Size size, const std::string& status) {
    for (auto* stage :
         {&removed_, &cleaned_, &source_, &regions_, &artifacts_, &first_, &confidence_, &retries_})
        stage->skipped(size, status);
}

void OcrPdf::borders(const cv::Mat& aligned, const cv::Mat& erase, const std::string& status) {
    cv::Mat overlay;
    cv::cvtColor(aligned, overlay, cv::COLOR_GRAY2BGR);
    overlay.setTo(red.bgr(), erase);
    removed_.append(overlay, status + " - red: border erasure mask");
}

void OcrPdf::append(const cv::Mat& cleaned, const tables_to_json::Grid& grid,
                    const CellTraces& cells, const std::string& status,
                    const OrientationDetails& orientations) {
    const auto tables = ordered_tables(grid);
    const bool any_ocr = std::any_of(cells.begin(), cells.end(), [](const auto& entry) {
        return !entry.second.attempts.empty();
    });
    const auto page = status + (any_ocr ? "" : " - OCR skipped");
    cleaned_.append(cleaned, page + " - prepared image");
    const auto draw = [&](StagePdf& stage, OcrView view, const std::string& title,
                          const std::vector<std::string>& notes) {
        stage.draw(
            cleaned.size(), page + " - " + title,
            [&](cairo_t* cr) {
                cairo_select_font_face(cr, "DejaVu Sans", CAIRO_FONT_SLANT_NORMAL,
                                       CAIRO_FONT_WEIGHT_NORMAL);
                for (size_t t = 0; t < tables.size(); ++t) {
                    const auto& table = tables[t];
                    for (size_t i = 0; i < table.cells.size(); ++i) {
                        const auto* cell = table.cells[i];
                        const auto& trace = cells.at(cell);
                        const auto id = "T" + std::to_string(t + 1) + " " + cell_id(table, i);
                        const auto label = ocr_label(view, trace);
                        if (view == OcrView::regions)
                            draw_region(cr, cell->bounds, trace, id + "  " + label.status);
                        else
                            draw_cell(cr, cell->bounds, id, label);
                    }
                    if (view == OcrView::regions)
                        draw_orientation(cr, orientations.at(table.group), grid.at(table.group));
                }
            },
            notes);
    };
    draw(source_, OcrView::source, "Text source",
         {"Green: PDF   Blue: OCR   Orange: pale recovery   Gray: skipped   Red outline: PDF "
          "rejected"});
    std::vector<std::string> notes{
        "Blue: table and first reading crop   Dashed gray: skipped cell",
        "Votes (CW): green + support, red - dissent, gray abstain or ? no consensus"};
    for (size_t t = 0; t < tables.size(); ++t) {
        const auto& d = orientations.at(tables[t].group).record.decision;
        auto caption = "T" + std::to_string(t + 1) + "  " + orientation_status(d);
        if (d.correction) caption += " " + std::to_string(static_cast<int>(*d.correction)) + " CW";
        notes.push_back(caption + "  " + std::string(d.reason));
    }
    draw(regions_, OcrView::regions, "First-pass segmentation and orientation", notes);
    artifacts_.append(
        cleaned, page + " - artifact retries: blue crop, red stroke evidence", [&](cairo_t* cr) {
            constexpr double scale = pdf::points_per_pixel(pdf::default_dpi);
            for (size_t t = 0; t < tables.size(); ++t) {
                const auto& table = tables[t];
                for (size_t i = 0; i < table.cells.size(); ++i) {
                    const auto* cell = table.cells[i];
                    const auto& trace = cells.at(cell);
                    if (!trace.artifact) continue;
                    const auto& crop = trace.attempts.back().crop;
                    blue.paint(cr);
                    cairo_set_line_width(cr, 0.8);
                    cairo_rectangle(cr, crop.x * scale, crop.y * scale, crop.width * scale,
                                    crop.height * scale);
                    cairo_stroke(cr);
                    red.paint(cr, 0.65);
                    for (const auto& ink : trace.artifact->evidence)
                        cairo_rectangle(cr, ink.x * scale, ink.y * scale, ink.width * scale,
                                        ink.height * scale);
                    cairo_fill(cr);
                    const auto box = cell->bounds;
                    fitted_text(cr, {box.x, box.y, box.width, std::min(8., box.height)},
                                "T" + std::to_string(t + 1) + " " + cell_id(table, i), 6);
                }
            }
        });
    draw(first_, OcrView::first, "First reading before retries",
         {"Red outline: empty OCR reading or failed confidence check"});
    draw(confidence_, OcrView::confidence, "First-pass word mean (rounded down)",
         {"Green: 90+   Yellow: 75–89   Orange: 50–74   Red: below 50   Blue: PDF   Gray: skipped  "
          " ?: unknown"});
    draw(retries_, OcrView::retries, "Retries",
         {"Gray: none   Green: changed   Yellow: confirmed   Orange: alternatives rejected",
          "* Selected attempt   Red outline: unresolved or rejected   A change does not imply "
          "improvement."});
}

void OcrPdf::publish(int expected_pages) {
    for (auto* stage :
         {&removed_, &cleaned_, &source_, &regions_, &artifacts_, &first_, &confidence_, &retries_})
        stage->publish(expected_pages);
}
} // namespace parsing::debug
