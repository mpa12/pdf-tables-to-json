#pragma once
#include "pdf/coordinates.h"
#include "pdf/raster_writer.h"
#include <opencv2/imgproc.hpp>
#include <poppler/cpp/poppler-document.h>
#include <poppler/cpp/poppler-image.h>
#include <poppler/cpp/poppler-page-renderer.h>
#include <poppler/cpp/poppler-page.h>
#include <cairo/cairo-pdf.h>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>
#include <unistd.h>

namespace parsing::contrast_pdf {
namespace fs = std::filesystem;
constexpr double dpi = pdf::default_dpi;
constexpr int default_threshold = 180;
cv::Mat remove_low_contrast(const cv::Mat& image, int threshold);
using pdf::append_page;
using pdf::check_cairo;
using pdf::Context;
using pdf::Surface;
void process_pdf(const fs::path& input, int threshold = default_threshold);
} // namespace parsing::contrast_pdf
