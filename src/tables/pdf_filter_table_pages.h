#include "pdf/raster_writer.h"
#pragma once
#include "image/line_detection.h"
#include <opencv2/imgproc.hpp>
#include <poppler/cpp/poppler-document.h>
#include <poppler/cpp/poppler-image.h>
#include <poppler/cpp/poppler-page-renderer.h>
#include <poppler/cpp/poppler-page.h>
#include <cairo/cairo-pdf.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>
#include <unistd.h>

namespace parsing::detect_tables_pdf {
namespace fs = std::filesystem;
constexpr double dpi = 300.0;
constexpr double minimum_fraction = 0.02;
bool has_table_mask(const cv::Mat& mask);
bool has_table(const cv::Mat& image);
using pdf::append_page;
using pdf::check_cairo;
using pdf::Context;
using pdf::Surface;
void process_pdf(const fs::path& input);
} // namespace parsing::detect_tables_pdf
