#include "debug/final_pdf.h"
#include <algorithm>

namespace parsing::debug {
void draw_final(StagePdf& stage, cv::Size size, const std::string& status,
                const tables_to_json::ExportMap& mapping,
                const std::vector<tables_to_json::Table>& tables) {
    if (tables.empty()) {
        stage.skipped(size, status + " - no exported tables");
        return;
    }
    stage.draw(size, status + " - final result",
               [&](cairo_t* cr) {
                   cairo_select_font_face(cr, "DejaVu Sans", CAIRO_FONT_SLANT_NORMAL,
                                          CAIRO_FONT_WEIGHT_NORMAL);
                   cairo_set_line_width(cr, 0.6);
                   cairo_set_source_rgb(cr, 0.28, 0.32, 0.38);
                   for (size_t t = 0; t < tables.size(); ++t) {
                       for (size_t r = 0; r < tables[t].size(); ++r) {
                           const auto& row = tables[t][r];
                           for (size_t i = 0; i < row.size(); ++i) {
                               const auto& b = mapping.at(t).rows.at(r).at(i)->bounds;
                               cairo_rectangle(cr, b.x, b.y, b.width, b.height);
                               cairo_stroke(cr);
                               const double pad = std::min({2., b.height / 6, b.width / 6});
                               fitted_text(
                                   cr,
                                   {b.x + pad, b.y + pad, b.width - 2 * pad, b.height - 2 * pad},
                                   row[i], 11);
                           }
                       }
                   }
               },
               {});
}
} // namespace parsing::debug
