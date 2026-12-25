#include "pdf/render.h"
#include "io/files.h"
#include "pdf/pdf_enhance_contrast.h"

namespace parsing::contrast_pdf {

void process_pdf(const fs::path& input, int threshold) {
    if (threshold < 0 || threshold > 255) {
        throw std::runtime_error("Threshold must be an integer from 0 to 255.");
    }
    if (input.is_absolute() || !fs::is_regular_file(input)) {
        throw std::runtime_error("Pass a relative path to an existing PDF file.");
    }
    std::unique_ptr<poppler::document> document(poppler::document::load_from_file(input.string()));
    if (!document || document->is_locked() || document->pages() == 0) {
        throw std::runtime_error("Cannot open PDF: invalid, empty, or password protected.");
    }
    if (!poppler::page_renderer::can_render()) {
        throw std::runtime_error("Poppler rendering support is unavailable.");
    }
    const fs::path output = fs::path("output/contrast_docs") / input.filename();
    fs::create_directories(output.parent_path());
    if (fs::exists(output)) {
        throw std::runtime_error("Output already exists; move or remove it first: " +
                                 output.string());
    }
    io::Temporary temporary_owner(output.string() + ".tmp.XXXXXX", false,
                                  "Cannot create temporary output PDF.");
    const fs::path& temporary = temporary_owner.path();
    try {
        Surface pdf(cairo_pdf_surface_create(temporary.c_str(), 1, 1), cairo_surface_destroy);
        check_cairo(cairo_surface_status(pdf.get()));
        Context context(cairo_create(pdf.get()), cairo_destroy);
        check_cairo(cairo_status(context.get()));
        poppler::page_renderer renderer;
        renderer.set_image_format(poppler::image::format_bgr24);
        renderer.set_render_hint(poppler::page_renderer::antialiasing, true);
        renderer.set_render_hint(poppler::page_renderer::text_antialiasing, true);
        for (int index = 0; index < document->pages(); ++index) {
            std::unique_ptr<poppler::page> page(document->create_page(index));
            if (!page) {
                throw std::runtime_error("Cannot load page " + std::to_string(index + 1));
            }
            poppler::image rendered = pdf::render(renderer, *page, dpi);
            if (!rendered.is_valid() || rendered.format() != poppler::image::format_bgr24) {
                throw std::runtime_error("Cannot render page " + std::to_string(index + 1));
            }
            cv::Mat image(rendered.height(), rendered.width(), CV_8UC3, rendered.data(),
                          rendered.bytes_per_row());
            const cv::Mat binary = remove_low_contrast(image, threshold);
            append_page(pdf.get(), context.get(), binary, image.cols * 72.0 / dpi,
                        image.rows * 72.0 / dpi);
            std::cout << "Page " << index + 1 << '/' << document->pages()
                      << ": grayscale, threshold " << threshold << '\n';
        }
        cairo_surface_finish(pdf.get());
        check_cairo(cairo_surface_status(pdf.get()));
        // Publish the complete file without replacing an existing result.
        io::publish(temporary, output);
        fs::remove(temporary);
    } catch (...) {
        std::error_code ignored;
        fs::remove(temporary, ignored);
        throw;
    }
    std::cout << "Saved: " << output.string() << '\n';
}

} // namespace parsing::contrast_pdf
