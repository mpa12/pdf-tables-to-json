#include "pdf/raster_writer.h"
#include "pdf/coordinates.h"
#include "pdf/render.h"
#include "io/files.h"
#include <iostream>
#include <string>
#include <cstdint>
#include <stdexcept>
#include <cmath>
#include <limits>
namespace parsing::pdf {
void check_cairo(cairo_status_t status) {
    if (status != CAIRO_STATUS_SUCCESS) {
        throw std::runtime_error(cairo_status_to_string(status));
    }
}

void paint_raster(cairo_surface_t* pdf, cairo_t* context, const cv::Mat& image, double width_points,
                  double height_points, double footer_points) {
    if (image.empty() || image.cols <= 0 || image.rows <= 0 ||
        (image.type() != CV_8UC1 && image.type() != CV_8UC3) ||
        !(width_points > 0 && height_points > 0 && std::isfinite(width_points) &&
          footer_points >= 0 && std::isfinite(height_points + footer_points)))
        throw std::invalid_argument("Invalid raster image or PDF page dimensions.");
    // Cairo RGB24 is a native-endian 32-bit word, not a packed RGB byte array.
    const int stride = cairo_format_stride_for_width(CAIRO_FORMAT_RGB24, image.cols);
    if (stride <= 0 ||
        static_cast<size_t>(image.rows) > std::numeric_limits<size_t>::max() / stride)
        throw std::overflow_error("Unsupported Cairo raster dimensions.");
    // Let Cairo check its own surface limits before allocating the backing store.
    Surface raster(cairo_image_surface_create(CAIRO_FORMAT_RGB24, image.cols, image.rows),
                   cairo_surface_destroy);
    check_cairo(cairo_surface_status(raster.get()));
    cairo_surface_flush(raster.get());
    auto* pixels = cairo_image_surface_get_data(raster.get());
    for (int y = 0; y < image.rows; ++y) {
        auto* row = reinterpret_cast<uint32_t*>(pixels + static_cast<size_t>(y) * stride);
        for (int x = 0; x < image.cols; ++x) {
            if (image.channels() == 1) {
                const uint32_t value = image.at<unsigned char>(y, x);
                row[x] = (value << 16) | (value << 8) | value;
            } else {
                const auto& color = image.at<cv::Vec3b>(y, x);
                row[x] = (uint32_t(color[2]) << 16) | (uint32_t(color[1]) << 8) | color[0];
            }
        }
    }
    cairo_surface_mark_dirty(raster.get());
    cairo_pdf_surface_set_size(pdf, width_points, height_points + footer_points);
    cairo_save(context);
    cairo_scale(context, width_points / image.cols, height_points / image.rows);
    cairo_set_source_surface(context, raster.get(), 0, 0);
    cairo_paint(context);
    cairo_restore(context);
    check_cairo(cairo_status(context));
}

void append_page(cairo_surface_t* pdf, cairo_t* context, const cv::Mat& image, double width_points,
                 double height_points) {
    paint_raster(pdf, context, image, width_points, height_points, 0);
    cairo_show_page(context);
    check_cairo(cairo_status(context));
    check_cairo(cairo_surface_status(pdf));
}

int transform_pdf(const std::filesystem::path& input, const std::filesystem::path& output,
                  double dpi, const ProcessPage& process) {
    io::require_relative_pdf(input);
    const auto document = open_document(input);
    require_rendering();
    io::prepare_output(output);
    const auto temporary =
        io::Temporary::file(output.string() + ".tmp.XXXXXX", "Cannot create temporary output PDF.");
    Surface surface(cairo_pdf_surface_create(temporary.path().c_str(), 1, 1),
                    cairo_surface_destroy);
    check_cairo(cairo_surface_status(surface.get()));
    Context context(cairo_create(surface.get()), cairo_destroy);
    check_cairo(cairo_status(context.get()));

    int written = 0;
    const AppendRaster append = [&](const cv::Mat& image) {
        append_page(surface.get(), context.get(), image, pixels_to_points(image.cols, dpi),
                    pixels_to_points(image.rows, dpi));
        ++written;
    };
    const Renderer renderer;
    const int count = document->pages();
    for (int index = 0; index < count; ++index) {
        const auto page = load_page(*document, index);
        auto rendered =
            renderer.render(*page, dpi, "Cannot render page " + std::to_string(index + 1));
        process(pixel_view(rendered), index + 1, count, append);
    }
    cairo_surface_finish(surface.get());
    check_cairo(cairo_surface_status(surface.get()));
    if (written != 0) {
        io::publish(temporary.path(), output);
        std::cout << "Saved: " << output.string() << '\n';
    }
    return written;
}
} // namespace parsing::pdf
