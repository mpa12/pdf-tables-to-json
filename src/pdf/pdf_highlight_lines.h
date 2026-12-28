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
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>
#include <unistd.h>

namespace parsing::red_lines_pdf {
namespace fs = std::filesystem;
constexpr double dpi = pdf::default_dpi;
constexpr double minimum_fraction = 0.10;
cv::Mat highlight_lines(const cv::Mat& image);
using pdf::append_page;
using pdf::check_cairo;
using pdf::Context;
using pdf::Surface;
void process_pdf(const fs::path& input);
} // namespace parsing::red_lines_pdf
