#pragma once
#include <cairo/cairo-pdf.h>
#include <opencv2/core.hpp>
#include <filesystem>
#include <functional>
#include <memory>
namespace parsing::pdf {
using Surface = std::unique_ptr<cairo_surface_t, decltype(&cairo_surface_destroy)>;
using Context = std::unique_ptr<cairo_t, decltype(&cairo_destroy)>;
void check_cairo(cairo_status_t status);
// Size the page and paint the image, leaving room below it for annotations.
void paint_raster(cairo_surface_t* pdf, cairo_t* context, const cv::Mat& image, double width_points,
                  double height_points, double footer_points);
void append_page(cairo_surface_t* pdf, cairo_t* context, const cv::Mat& image, double width_points,
                 double height_points);

// The BGR view and append function are valid only during the page callback.
// Append the final raster (possibly resized by deskew), or skip a filtered page.
using AppendRaster = std::function<void(const cv::Mat&)>;
using ProcessPage =
    std::function<void(const cv::Mat& bgr, int number, int count, const AppendRaster& append)>;
// Returns the number of published pages. An empty selection produces no file.
int transform_pdf(const std::filesystem::path& input, const std::filesystem::path& output,
                  double dpi, const ProcessPage& process);
} // namespace parsing::pdf
