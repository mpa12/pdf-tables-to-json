#pragma once
#include "io/files.h"
#include "pdf/raster_writer.h"
#include <fstream>
#include <functional>
#include <string>
#include <vector>

namespace parsing::debug {
// Render a UTF-8 value in PDF points without changing its line breaks.
void fitted_text(cairo_t* cr, const cv::Rect2d& box, const std::string& value, double size);

// One streaming, no-overwrite PDF. Only publish after every source page succeeds.
class StagePdf {
  public:
    explicit StagePdf(const std::filesystem::path& output);
    // Draw synchronously in PDF points over the raster, before the footer.
    using Overlay = std::function<void(cairo_t*)>;
    void append(const cv::Mat& image, const std::string& label, const Overlay& overlay = {},
                const std::vector<std::string>& notes = {});
    // Reconstruct in the same frame without embedding a page-sized blank raster.
    void draw(cv::Size size, const std::string& label, const Overlay& overlay,
              const std::vector<std::string>& notes);
    void skipped(cv::Size size, const std::string& label);
    void publish(int expected_pages = -1);

  private:
    void finish_page(double width, double height, const std::string& label, const Overlay& overlay,
                     const std::vector<std::string>& notes);

    std::filesystem::path output_;
    io::Temporary temporary_;
    std::ofstream stream_;
    pdf::Surface surface_;
    pdf::Context context_;
};
} // namespace parsing::debug
