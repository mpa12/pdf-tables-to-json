#pragma once

#include <cairo/cairo-pdf.h>
#include <filesystem>
#include <memory>
#include <stdexcept>

namespace test_support {

inline void create_pdf_fixture(const std::filesystem::path& path, bool table) {
    const std::unique_ptr<cairo_surface_t, decltype(&cairo_surface_destroy)> surface(
        cairo_pdf_surface_create(path.c_str(), table ? 600 : 144, table ? 400 : 144),
        cairo_surface_destroy);
    const std::unique_ptr<cairo_t, decltype(&cairo_destroy)> context(cairo_create(surface.get()),
                                                                     cairo_destroy);
    cairo_set_source_rgb(context.get(), 1, 1, 1);
    cairo_paint(context.get());
    if (table) {
        cairo_set_source_rgb(context.get(), 0, 0, 0);
        cairo_select_font_face(context.get(), "DejaVu Sans", CAIRO_FONT_SLANT_NORMAL,
                               CAIRO_FONT_WEIGHT_NORMAL);
        cairo_set_font_size(context.get(), 16);
        cairo_move_to(context.get(), 150, 210);
        cairo_show_text(context.get(), "FIRST");
        cairo_set_line_width(context.get(), 1);
        cairo_rectangle(context.get(), 50, 50, 500, 300);
        cairo_stroke(context.get());
    }
    cairo_show_page(context.get());
    if (cairo_status(context.get()) != CAIRO_STATUS_SUCCESS)
        throw std::runtime_error("Cannot draw PDF fixture: " + path.string());
    cairo_surface_finish(surface.get());
    if (cairo_surface_status(surface.get()) != CAIRO_STATUS_SUCCESS)
        throw std::runtime_error("Cannot write PDF fixture: " + path.string());
}

// At 300 dpi only the second page exceeds the signed pixel-count limit.
// A serial worker has already processed an exportable table when rendering fails.
inline void create_late_render_failure(const std::filesystem::path& path) {
    const std::unique_ptr<cairo_surface_t, decltype(&cairo_surface_destroy)> surface(
        cairo_pdf_surface_create(path.c_str(), 240, 240), cairo_surface_destroy);
    const std::unique_ptr<cairo_t, decltype(&cairo_destroy)> context(cairo_create(surface.get()),
                                                                     cairo_destroy);
    for (int page = 0; page < 4; ++page) {
        const int size = page == 1 ? 12000 : 240;
        cairo_pdf_surface_set_size(surface.get(), size, size);
        cairo_rectangle(context.get(), 20, 20, 200, 150);
        cairo_stroke(context.get());
        cairo_show_page(context.get());
    }
    cairo_surface_finish(surface.get());
    if (cairo_status(context.get()) != CAIRO_STATUS_SUCCESS ||
        cairo_surface_status(surface.get()) != CAIRO_STATUS_SUCCESS)
        throw std::runtime_error("Cannot write PDF fixture: " + path.string());
}

} // namespace test_support
