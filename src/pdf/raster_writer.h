#pragma once
#include <cairo/cairo-pdf.h>
#include <opencv2/core.hpp>
#include <memory>
namespace parsing::pdf {
using Surface = std::unique_ptr<cairo_surface_t, decltype(&cairo_surface_destroy)>;
using Context = std::unique_ptr<cairo_t, decltype(&cairo_destroy)>;
void check_cairo(cairo_status_t status);
void append_page(cairo_surface_t* pdf, cairo_t* context, const cv::Mat& image, double width_points,
                 double height_points);
} // namespace parsing::pdf
