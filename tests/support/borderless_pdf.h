#pragma once
#include "tables/borderless.h"
#include <cairo/cairo-pdf.h>
#include <memory>
#include <stdexcept>

namespace test_support {
using parsing::tables_to_json::Table;
enum class Rules { None, Header, Vertical, Horizontal, Inner, Full };
inline const Table amounts{{"Product", "Count", "Amount"},
                           {"Blue ink", "7", "1.50"},
                           {"Paper", "12", "23.40"},
                           {"Clip", "4", "0.99"}};

enum class Layout { Plain, Mixed, Wrapped, Spanning };
inline void draw_rows(cairo_t* cr, const Table& rows, Rules rules = Rules::None,
                      Layout layout = Layout::Plain) {
    const double pitch = layout == Layout::Wrapped ? 32 : 25;
    cairo_save(cr);
    cairo_select_font_face(cr, "DejaVu Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(cr, 11);
    cairo_set_line_width(cr, 0.8);
    for (size_t r = 0; r < rows.size(); ++r)
        for (size_t c = 0; c < rows[r].size(); ++c) {
            const auto& text = rows[r][c];
            cairo_text_extents_t extents;
            cairo_text_extents(cr, text.c_str(), &extents);
            double x = 30 + 155 * c;
            if (layout == Layout::Mixed && c) x += (120 - extents.x_advance) / (c == 1 ? 2 : 1);
            if (layout == Layout::Spanning && r == 0) x = 205 - extents.x_advance / 2;
            cairo_move_to(cr, x, 37 + pitch * r);
            const auto newline = text.find('\n');
            cairo_show_text(cr, text.substr(0, newline).c_str());
            if (newline != std::string::npos) {
                cairo_move_to(cr, x, 51 + pitch * r);
                cairo_show_text(cr, text.substr(newline + 1).c_str());
            }
        }
    const double bottom = 20 + pitch * rows.size();
    if (rules == Rules::Full) cairo_rectangle(cr, 20, 20, 465, bottom - 20);
    if (rules == Rules::Vertical || rules == Rules::Full || rules == Rules::Inner)
        for (double x : {175., 330.}) {
            cairo_move_to(cr, x, 20);
            cairo_line_to(cr, x, bottom);
        }
    if (rules == Rules::Horizontal || rules == Rules::Header || rules == Rules::Full ||
        rules == Rules::Inner)
        for (size_t r = 1; r < rows.size(); ++r) {
            cairo_move_to(cr, 20, 20 + pitch * r);
            cairo_line_to(cr, 485, 20 + pitch * r);
            if (rules == Rules::Header) break;
        }
    cairo_stroke(cr);
    cairo_restore(cr);
}

inline void text_pdf(const char* path, const Table& rows, Rules rules = Rules::None,
                     double scale = 1, Layout layout = Layout::Plain) {
    const double pitch = layout == Layout::Wrapped ? 32 : 25;
    const std::unique_ptr<cairo_surface_t, decltype(&cairo_surface_destroy)> surface(
        cairo_pdf_surface_create(path, 500 * scale, (40 + pitch * rows.size()) * scale),
        cairo_surface_destroy);
    std::unique_ptr<cairo_t, decltype(&cairo_destroy)> context(cairo_create(surface.get()),
                                                               cairo_destroy);
    auto* cr = context.get();
    cairo_scale(cr, scale, scale);
    draw_rows(cr, rows, rules, layout);
    cairo_show_page(cr);
    if (cairo_status(cr) != CAIRO_STATUS_SUCCESS)
        throw std::runtime_error("Cannot draw text fixture");
    context.reset();
    cairo_surface_finish(surface.get());
    if (cairo_surface_status(surface.get()) != CAIRO_STATUS_SUCCESS)
        throw std::runtime_error("Cannot write text fixture");
}
} // namespace test_support
