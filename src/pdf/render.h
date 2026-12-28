#pragma once
#include <opencv2/core.hpp>
#include <poppler/cpp/poppler-document.h>
#include <poppler/cpp/poppler-image.h>
#include <poppler/cpp/poppler-page-renderer.h>
#include <poppler/cpp/poppler-page.h>
#include <filesystem>
#include <memory>
#include <string>

namespace parsing::pdf {
[[nodiscard]] std::unique_ptr<poppler::document> open_document(const std::filesystem::path& input);
void require_rendering();
[[nodiscard]] std::unique_ptr<poppler::page> load_page(poppler::document& document, int index,
                                                       const char* error = nullptr);
void check_render_dimensions(double width_points, double height_points, double dpi);

class Renderer {
  public:
    explicit Renderer(poppler::image::format_enum format = poppler::image::format_bgr24);
    [[nodiscard]] poppler::image render(poppler::page& page, double dpi,
                                        const std::string& error) const;

  private:
    poppler::page_renderer renderer_;
};

// This Mat and its ROIs borrow Poppler's packed RGB/BGR storage. Keep the
// render alive and unchanged, or clone the pixels before retaining a view.
[[nodiscard]] cv::Mat pixel_view(poppler::image& image);
} // namespace parsing::pdf
