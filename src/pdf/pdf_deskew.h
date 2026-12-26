#pragma once
#include "pdf/coordinates.h"
#include "pdf/raster_writer.h"
#include <opencv2/imgproc.hpp>
#include "image/line_detection.h"
#include <poppler/cpp/poppler-document.h>
#include <poppler/cpp/poppler-image.h>
#include <poppler/cpp/poppler-page-renderer.h>
#include <poppler/cpp/poppler-page.h>
#include <cairo/cairo-pdf.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>
#include <unistd.h>

namespace parsing::rotate_pdf {
namespace fs = std::filesystem;
constexpr double dpi = pdf::default_dpi;
constexpr double minimum_fraction = 0.10;
struct Alignment {
    double angle;
};
std::optional<Alignment> find_alignment(const cv::Mat& image);
std::optional<Alignment> find_table_alignment(const cv::Mat& image);
struct Rotation {
    cv::Size size;
    cv::Matx23d matrix;
    cv::Mat apply(const cv::Mat& image) const;
    cv::Rect2d bounds(const cv::Rect2d& box) const;
};
Rotation rotation(cv::Size source, double angle);
cv::Mat rotate_image(const cv::Mat& image, double angle);
using pdf::append_page;
using pdf::check_cairo;
using pdf::Context;
using pdf::Surface;
void process_pdf(const fs::path& input);
} // namespace parsing::rotate_pdf
