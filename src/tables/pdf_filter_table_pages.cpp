#include "pdf/render.h"
#include "io/files.h"
#include "tables/pdf_filter_table_pages.h"

namespace parsing::detect_tables_pdf {

bool has_table(const cv::Mat& image) {
    const auto detected = line_detection::detect(image, {minimum_fraction, true});
    return has_table_mask(line_detection::rasterize(detected, image.size()));
}

bool has_table_mask(const cv::Mat& mask) {
    // A closed frame has an interior contour. Unlike a bounding box, this does
    // not turn four disconnected lines or a three-sided frame into a table.
    std::vector<std::vector<cv::Point>> contours;
    std::vector<cv::Vec4i> hierarchy;
    cv::findContours(mask, contours, hierarchy, cv::RETR_TREE, cv::CHAIN_APPROX_SIMPLE);
    for (size_t i = 0; i < contours.size(); ++i) {
        int depth = 0;
        for (int parent = hierarchy[i][3]; parent >= 0; parent = hierarchy[parent][3]) ++depth;
        if (depth % 2 == 0) continue;
        std::vector<cv::Point> corners;
        cv::approxPolyDP(contours[i], corners, 0.015 * cv::arcLength(contours[i], true), true);
        if (corners.size() != 4 || !cv::isContourConvex(corners)) continue;
        bool rectangle = true;
        for (size_t j = 0; j < 4; ++j) {
            const cv::Point2d a = corners[(j + 3) % 4] - corners[j];
            const cv::Point2d b = corners[(j + 1) % 4] - corners[j];
            const double la = cv::norm(a), lb = cv::norm(b);
            // Reject rule thickness and allow up to 10 degrees of scan distortion.
            if (la < 20 || lb < 20 || std::abs(a.dot(b)) > la * lb * std::sin(10 * CV_PI / 180)) {
                rectangle = false;
                break;
            }
        }
        if (rectangle) return true;
    }
    return false;
}

void process_pdf(const fs::path& input) {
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
    const fs::path output = fs::path("output/detect_tables_docs") / input.filename();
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
        int kept_pages = 0;
        for (int index = 0; index < document->pages(); ++index) {
            std::unique_ptr<poppler::page> page(document->create_page(index));
            if (!page) throw std::runtime_error("Cannot load page " + std::to_string(index + 1));
            poppler::image rendered = pdf::render(renderer, *page, dpi);
            if (!rendered.is_valid() || rendered.format() != poppler::image::format_bgr24) {
                throw std::runtime_error("Cannot render page " + std::to_string(index + 1));
            }
            cv::Mat image(rendered.height(), rendered.width(), CV_8UC3, rendered.data(),
                          rendered.bytes_per_row());
            const bool table = has_table(image);
            std::cout << "Page " << index + 1 << '/' << document->pages()
                      << (table ? ": table found; kept\n" : ": no table; removed\n");
            if (!table) continue;
            append_page(pdf.get(), context.get(), image, image.cols * 72.0 / dpi,
                        image.rows * 72.0 / dpi);
            ++kept_pages;
        }
        cairo_surface_finish(pdf.get());
        check_cairo(cairo_surface_status(pdf.get()));
        if (kept_pages == 0) {
            fs::remove(temporary);
            std::cout << "No tables found; output PDF not created.\n";
            return;
        }
        io::publish(temporary, output);
        fs::remove(temporary);
    } catch (...) {
        std::error_code ignored;
        fs::remove(temporary, ignored);
        throw;
    }
    std::cout << "Saved: " << output.string() << '\n';
}

} // namespace parsing::detect_tables_pdf
