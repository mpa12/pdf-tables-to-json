#include "ocr/text_layer_pdf.h"
using namespace parsing::text_layer_pdf;
#include <cairo/cairo-pdf.h>

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

int main() {
    try {
        std::string pattern = (fs::temp_directory_path() / "ocr-test-XXXXXX").string();
        std::vector<char> name(pattern.begin(), pattern.end());
        name.push_back('\0');
        require(mkdtemp(name.data()), "Cannot create fixture directory");
        const fs::path directory(name.data()), previous = fs::current_path();
        fs::current_path(directory);
        // Hundreds of overlays used to exceed readers' Form XObject nesting
        // limit. Put identifiable text in every layer, especially the first.
        const size_t layer_count = 300;
        auto* layers = cairo_pdf_surface_create("dense-regions.pdf", 600, 900);
        auto* lc = cairo_create(layers);
        cairo_select_font_face(lc, "DejaVu Sans", CAIRO_FONT_SLANT_NORMAL,
                               CAIRO_FONT_WEIGHT_NORMAL);
        cairo_set_font_size(lc, 10);
        for (size_t i = 0; i < layer_count; ++i) {
            cairo_move_to(lc, 20 + (i % 5) * 110, 20 + (i / 5) * 14);
            const auto label = "LAYER" + std::to_string(1000 + i);
            cairo_show_text(lc, label.c_str());
            cairo_show_page(lc);
        }
        cairo_destroy(lc);
        cairo_surface_destroy(layers);
        const auto merged = merge_regions("dense-regions.pdf", layer_count, directory, "dense");
        std::unique_ptr<poppler::document> dense(
            poppler::document::load_from_file(merged.string()));
        require(dense && dense->pages() == 1, "Dense merge must produce one page");
        std::unique_ptr<poppler::page> dp(dense->create_page(0));
        const auto dense_bytes = dp->text().to_utf8();
        const std::string dense_text(dense_bytes.begin(), dense_bytes.end());
        require(dp->text_list().size() == layer_count, "Dense merge lost or duplicated words");
        for (size_t i = 0; i < layer_count; ++i) {
            const auto label = "LAYER" + std::to_string(1000 + i);
            const auto at = dense_text.find(label);
            require(at != std::string::npos, "Dense merge lost an earlier layer");
            require(dense_text.find(label, at + 1) == std::string::npos,
                    "Dense merge duplicated a layer");
        }
        for (const auto& word : dp->text_list()) {
            const auto bytes = word.text().to_utf8();
            const size_t i = std::stoul(std::string(bytes.begin(), bytes.end()).substr(5)) - 1000;
            const auto box = word.bbox();
            const double x = 20 + (i % 5) * 110, baseline = 20 + (i / 5) * 14;
            require(std::abs(box.left() - x) < 2 && box.top() > baseline - 14 &&
                        box.bottom() < baseline + 4,
                    "Dense merge shifted text coordinates");
        }
        require(dp->page_rect().width() == 600 && dp->page_rect().height() == 900,
                "Dense merge changed page size");
        // Also exercise the zero/single/odd-count paths without OCR.
        bool empty_refused = false;
        try {
            merge_regions("dense-regions.pdf", 0, directory, "empty");
        } catch (const std::exception&) {
            empty_refused = true;
        }
        require(empty_refused, "Empty merge accepted");
        for (size_t count : {size_t(1), size_t(3)}) {
            const auto path = merge_regions("dense-regions.pdf", count, directory,
                                            "small-" + std::to_string(count));
            std::unique_ptr<poppler::document> small(
                poppler::document::load_from_file(path.string()));
            std::unique_ptr<poppler::page> sp(small->create_page(0));
            require(sp->text_list().size() == count, "Single/odd merge lost text");
        }
        auto* raster = cairo_image_surface_create(CAIRO_FORMAT_RGB24, 1200, 900);
        auto* cr = cairo_create(raster);
        cairo_set_source_rgb(cr, 1, 1, 1);
        cairo_paint(cr);
        cairo_set_source_rgb(cr, 0, 0, 0);
        cairo_set_line_width(cr, 3);
        for (int y : {200, 400, 600}) {
            cairo_move_to(cr, 100, y);
            cairo_line_to(cr, 1100, y);
        }
        for (int x : {100, 1100}) {
            cairo_move_to(cr, x, 200);
            cairo_line_to(cr, x, 600);
        }
        cairo_move_to(cr, 600, 400);
        cairo_line_to(cr, 600, 600);
        cairo_stroke(cr);
        cairo_select_font_face(cr, "DejaVu Sans", CAIRO_FONT_SLANT_NORMAL,
                               CAIRO_FONT_WEIGHT_NORMAL);
        cairo_set_font_size(cr, 50);
        const auto text = [&](int x, int y, const char* value) {
            cairo_move_to(cr, x, y);
            cairo_show_text(cr, value);
        };
        text(100, 100, "OUTSIDE TITLE");
        text(150, 300, "MERGED HEADER");
        text(150, 520, "12345");
        text(650, 520, "67890");
        cairo_destroy(cr);
        auto* pdf = cairo_pdf_surface_create("fixture.pdf", 288, 216);
        cr = cairo_create(pdf);
        cairo_scale(cr, 72.0 / dpi, 72.0 / dpi);
        cairo_set_source_surface(cr, raster, 0, 0);
        cairo_paint(cr);
        cairo_show_page(cr);
        cairo_identity_matrix(cr);
        cairo_pdf_surface_set_size(pdf, 144, 216);
        cairo_show_page(cr);
        cairo_destroy(cr);
        cairo_surface_destroy(raster);
        cairo_surface_destroy(pdf);
        process_pdf("fixture.pdf", "eng");
        std::unique_ptr<poppler::document> source(poppler::document::load_from_file("fixture.pdf"));
        std::unique_ptr<poppler::document> result(
            poppler::document::load_from_file("output/text_layer_docs/fixture.pdf"));
        require(source && result && result->pages() == 2, "Page count changed");
        poppler::page_renderer renderer;
        renderer.set_image_format(poppler::image::format_rgb24);
        for (int i = 0; i < 2; ++i) {
            std::unique_ptr<poppler::page> before(source->create_page(i)),
                after(result->create_page(i));
            auto a = renderer.render_page(before.get(), dpi, dpi);
            auto b = renderer.render_page(after.get(), dpi, dpi);
            require(a.width() == b.width() && a.height() == b.height(), "Page dimensions changed");
            for (int y = 0; y < a.height(); ++y)
                require(std::equal(a.const_data() + y * a.bytes_per_row(),
                                   a.const_data() + y * a.bytes_per_row() + a.width() * 3,
                                   b.const_data() + y * b.bytes_per_row()),
                        "Original appearance changed");
            const auto utf8 = after->text().to_utf8();
            const std::string content(utf8.begin(), utf8.end());
            if (i == 0) {
                std::cout << "Extracted text: " << content << '\n';
                for (const auto* expected : {"OUTSIDE", "MERGED", "12345", "67890"}) {
                    const auto first = content.find(expected);
                    require(first != std::string::npos, "OCR text missing");
                    require(content.find(expected, first + 1) == std::string::npos,
                            "OCR text duplicated");
                }
                bool aligned = false;
                for (const auto& word : after->text_list()) {
                    const auto bytes = word.text().to_utf8();
                    if (std::string(bytes.begin(), bytes.end()) == "67890") {
                        const auto box = word.bbox();
                        aligned = box.left() > 150 && box.left() < 165 && box.top() > 110 &&
                                  box.bottom() < 130;
                    }
                }
                require(aligned, "Cell text coordinates shifted");
            } else
                require(content.find_first_not_of(" \t\r\n\f") == std::string::npos,
                        "Blank page changed");
        }
        bool refused = false;
        try {
            process_pdf("fixture.pdf", "eng");
        } catch (const std::exception&) {
            refused = true;
        }
        require(refused, "Existing output overwritten");
        fs::current_path(previous);
        fs::remove_all(directory);
        std::cout << "All text layer tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Test failed: " << error.what() << '\n';
        return 1;
    }
}
