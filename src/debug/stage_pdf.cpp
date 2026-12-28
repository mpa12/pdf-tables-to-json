#include "debug/stage_pdf.h"
#include "pdf/coordinates.h"
#include "pdf/render.h"
#include <sstream>
#include <algorithm>
#include <stdexcept>

namespace parsing::debug {
namespace {
constexpr double footer = 16;

// Cairo's filename backend may miss a buffered write failure on close. Keep
// ownership of the stream and check both the callback and the final close.
cairo_status_t write_pdf(void* closure, const unsigned char* data, unsigned int length) noexcept {
    auto& stream = *static_cast<std::ofstream*>(closure);
    stream.write(reinterpret_cast<const char*>(data), length);
    return stream ? CAIRO_STATUS_SUCCESS : CAIRO_STATUS_WRITE_ERROR;
}

double points(int pixels) {
    return pdf::pixels_to_points(pixels, pdf::default_dpi);
}
} // namespace

void fitted_text(cairo_t* cr, const cv::Rect2d& box, const std::string& value, double size) {
    if (box.empty() || value.empty()) return;
    cairo_save(cr);
    cairo_rectangle(cr, box.x, box.y, box.width, box.height);
    cairo_clip(cr);
    cairo_set_font_size(cr, size);
    cairo_set_source_rgb(cr, 0.08, 0.10, 0.16);
    std::istringstream input(value);
    std::vector<std::string> lines;
    double width = 1;
    for (std::string line; std::getline(input, line);) {
        cairo_text_extents_t ext{};
        cairo_text_extents(cr, line.c_str(), &ext);
        width = std::max(width, ext.width);
        lines.push_back(std::move(line));
    }
    const double pitch = size * 1.3;
    const double scale = std::min({1., box.width / width, box.height / (pitch * lines.size())});
    cairo_translate(cr, box.x, box.y + (box.height - pitch * scale * lines.size()) / 2);
    cairo_scale(cr, scale, scale);
    for (const auto& line : lines) {
        cairo_text_extents_t ext{};
        cairo_text_extents(cr, line.c_str(), &ext);
        cairo_move_to(cr, (box.width / scale - ext.width) / 2 - ext.x_bearing, size);
        cairo_show_text(cr, line.c_str());
        cairo_translate(cr, 0, pitch);
    }
    cairo_restore(cr);
}

StagePdf::StagePdf(const std::filesystem::path& output)
    : output_(output), temporary_(io::Temporary::file(output.string() + ".tmp.XXXXXX",
                                                      "Cannot create diagnostic PDF")),
      stream_(temporary_.path(), std::ios::binary),
      surface_(cairo_pdf_surface_create_for_stream(write_pdf, &stream_, 1, 1),
               cairo_surface_destroy),
      context_(cairo_create(surface_.get()), cairo_destroy) {
    io::prepare_output(output_);
    if (!stream_) throw std::runtime_error("Cannot open diagnostic PDF.");
    pdf::check_cairo(cairo_surface_status(surface_.get()));
    pdf::check_cairo(cairo_status(context_.get()));
}

void StagePdf::append(const cv::Mat& image, const std::string& label, const Overlay& overlay,
                      const std::vector<std::string>& notes) {
    const double width = points(image.cols), height = points(image.rows);
    pdf::paint_raster(surface_.get(), context_.get(), image, width, height,
                      footer * (1 + notes.size()));
    finish_page(width, height, label, overlay, notes);
}

void StagePdf::draw(cv::Size size, const std::string& label, const Overlay& overlay,
                    const std::vector<std::string>& notes) {
    const double width = points(size.width), height = points(size.height);
    cairo_pdf_surface_set_size(surface_.get(), width, height + footer * (1 + notes.size()));
    finish_page(width, height, label, overlay, notes);
}

void StagePdf::skipped(cv::Size size, const std::string& label) {
    draw(size, label, {}, {});
}

void StagePdf::finish_page(double width, double height, const std::string& label,
                           const Overlay& overlay, const std::vector<std::string>& notes) {
    auto* cr = context_.get();
    if (overlay) {
        cairo_save(cr);
        cairo_rectangle(cr, 0, 0, width, height);
        cairo_clip(cr);
        overlay(cr);
        cairo_restore(cr);
    }
    const auto line = [&](const std::string& text) {
        cairo_save(cr);
        cairo_select_font_face(cr, "DejaVu Sans", CAIRO_FONT_SLANT_NORMAL,
                               CAIRO_FONT_WEIGHT_NORMAL);
        cairo_set_font_size(cr, 9);
        cairo_text_extents_t extents{};
        cairo_text_extents(cr, text.c_str(), &extents);
        constexpr double padding = 3;
        const double scale = std::min(1.0, width / (extents.x_advance + 2 * padding));
        cairo_translate(cr, padding * scale, height + 11);
        cairo_scale(cr, scale, scale);
        cairo_move_to(cr, 0, 0);
        cairo_show_text(cr, text.c_str());
        cairo_restore(cr);
        height += footer;
    };
    line(label);
    for (const auto& note : notes) line(note);
    cairo_show_page(cr);
    pdf::check_cairo(cairo_status(cr));
    pdf::check_cairo(cairo_surface_status(surface_.get()));
}

void StagePdf::publish(int expected_pages) {
    cairo_surface_finish(surface_.get());
    pdf::check_cairo(cairo_surface_status(surface_.get()));
    stream_.close();
    if (!stream_) throw std::runtime_error("Cannot finish diagnostic PDF: " + output_.string());
    const int pages = pdf::open_document(temporary_.path())->pages();
    if (expected_pages >= 0 && pages != expected_pages)
        throw std::runtime_error("Wrong diagnostic page count: " + output_.string());
    io::publish(temporary_.path(), output_);
}
} // namespace parsing::debug
