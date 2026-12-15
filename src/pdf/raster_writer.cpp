#include "pdf/raster_writer.h"
#include <cstdint>
#include <stdexcept>
#include <vector>
namespace parsing::pdf {
void check_cairo(cairo_status_t status) {
    if (status != CAIRO_STATUS_SUCCESS) {
        throw std::runtime_error(cairo_status_to_string(status));
    }
}

void append_page(cairo_surface_t* pdf, cairo_t* context, const cv::Mat& image, double width_points,
                 double height_points) {
    // Cairo RGB24 is a native-endian 32-bit word, not a packed RGB byte array.
    const int stride = cairo_format_stride_for_width(CAIRO_FORMAT_RGB24, image.cols);
    std::vector<unsigned char> pixels(static_cast<size_t>(stride) * image.rows);
    for (int y = 0; y < image.rows; ++y) {
        auto* row = reinterpret_cast<uint32_t*>(pixels.data() + static_cast<size_t>(y) * stride);
        for (int x = 0; x < image.cols; ++x) {
            if (image.channels() == 1) {
                const uint32_t value = image.at<unsigned char>(y, x);
                row[x] = (value << 16) | (value << 8) | value;
            } else {
                const auto color = image.at<cv::Vec3b>(y, x);
                row[x] = (uint32_t(color[2]) << 16) | (uint32_t(color[1]) << 8) | color[0];
            }
        }
    }
    Surface raster(cairo_image_surface_create_for_data(pixels.data(), CAIRO_FORMAT_RGB24,
                                                       image.cols, image.rows, stride),
                   cairo_surface_destroy);
    check_cairo(cairo_surface_status(raster.get()));
    cairo_pdf_surface_set_size(pdf, width_points, height_points);
    cairo_save(context);
    cairo_scale(context, width_points / image.cols, height_points / image.rows);
    cairo_set_source_surface(context, raster.get(), 0, 0);
    cairo_paint(context);
    cairo_restore(context);
    cairo_show_page(context);
    check_cairo(cairo_status(context));
    check_cairo(cairo_surface_status(pdf));
}

} // namespace parsing::pdf
