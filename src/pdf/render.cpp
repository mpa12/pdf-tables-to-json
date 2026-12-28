#include "pdf/render.h"
#include "pdf/coordinates.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace parsing::pdf {
std::unique_ptr<poppler::document> open_document(const std::filesystem::path& input) {
    std::unique_ptr<poppler::document> document(poppler::document::load_from_file(input.string()));
    if (!document || document->is_locked() || document->pages() == 0)
        throw std::runtime_error("Cannot open PDF: invalid, empty, or password protected.");
    return document;
}

void require_rendering() {
    if (!poppler::page_renderer::can_render())
        throw std::runtime_error("Poppler rendering support is unavailable.");
}

std::unique_ptr<poppler::page> load_page(poppler::document& document, int index,
                                         const char* error) {
    std::unique_ptr<poppler::page> page(document.create_page(index));
    if (!page)
        throw std::runtime_error(error ? error : "Cannot load page " + std::to_string(index + 1));
    return page;
}

void check_render_dimensions(double width_points, double height_points, double dpi) {
    if (!(width_points > 0 && height_points > 0 && dpi > 0 && std::isfinite(width_points) &&
          std::isfinite(height_points) && std::isfinite(dpi)))
        throw std::invalid_argument("Invalid PDF page raster dimensions or DPI.");
    const double width = std::ceil(points_to_pixels(width_points, dpi));
    const double height = std::ceil(points_to_pixels(height_points, dpi));
    // Pixel counts and padded RGB strides use int. Rotation can swap the axes.
    constexpr int limit = std::numeric_limits<int>::max();
    if (!(width >= 1 && height >= 1 && std::max(width, height) <= (limit - 3) / 3 &&
          width <= limit / height))
        throw std::overflow_error("Unsupported PDF page raster dimensions.");
    const auto check_storage = [](size_t cols, size_t rows) {
        const size_t stride = (cols * 3 + 3) / 4 * 4;
        if (rows > std::numeric_limits<size_t>::max() / stride)
            throw std::overflow_error("Unsupported PDF page raster dimensions.");
    };
    check_storage(static_cast<size_t>(width), static_cast<size_t>(height));
    check_storage(static_cast<size_t>(height), static_cast<size_t>(width));
}

Renderer::Renderer(poppler::image::format_enum format) {
    if (format != poppler::image::format_bgr24 && format != poppler::image::format_rgb24)
        throw std::invalid_argument("Expected a packed RGB or BGR renderer.");
    renderer_.set_image_format(format);
    renderer_.set_render_hint(poppler::page_renderer::antialiasing, true);
    renderer_.set_render_hint(poppler::page_renderer::text_antialiasing, true);
}

poppler::image Renderer::render(poppler::page& page, double dpi, const std::string& error) const {
    const auto box = page.page_rect();
    check_render_dimensions(box.width(), box.height(), dpi);
    auto image = renderer_.render_page(&page, dpi, dpi);
    if (!image.is_valid() || image.format() != renderer_.image_format())
        throw std::runtime_error(error);
    return image;
}

cv::Mat pixel_view(poppler::image& image) {
    return {image.height(), image.width(), CV_8UC3, image.data(),
            static_cast<size_t>(image.bytes_per_row())};
}
} // namespace parsing::pdf
