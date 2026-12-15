#include "ocr/text_layer_pdf.h"
using namespace parsing::text_layer_pdf;
#include <cairo/cairo-pdf.h>

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void test_border_cleaning() {
    cv::Mat source(500, 700, CV_8UC3, cv::Scalar::all(255));
    // Measured rule width excludes a ragged two-pixel fringe, as in the scan.
    line_detection::Result rules{{{{50, 40, 50, 450}, false, 0, 3},
                                  {{50, 40, 650, 40}, true, 0, 3}}};
    line_detection::draw(source, rules, cv::Scalar::all(0));
    for (int y = 55; y < 440; y += 17)
        cv::rectangle(source, {51, y, 2, 12}, cv::Scalar::all(80), cv::FILLED);
    for (int x = 70; x < 640; x += 23)
        cv::rectangle(source, {x, 41, 15, 2}, cv::Scalar::all(150), cv::FILLED);
    // Short divider belongs to a confirmed cell. Another short candidate is a
    // real pipe inside it; the short mask must NOT be dilated before selection.
    const cv::Rect cell(200, 150, 300, 180);
    line_detection::Result short_lines{{{{200, 150, 200, 329}, false, 0, 3},
                                        {{300, 200, 300, 245}, false, 0, 3}}};
    line_detection::draw(source, short_lines, cv::Scalar::all(0));
    cv::rectangle(source, {201, 170, 2, 130}, cv::Scalar::all(100), cv::FILLED);
    // Letters/numbers start just outside the bounded erasure corridor.
    cv::putText(source, "A1B2", {56, 120}, cv::FONT_HERSHEY_SIMPLEX, 1,
                cv::Scalar::all(0), 2);
    cv::putText(source, "42", {206, 195}, cv::FONT_HERSHEY_SIMPLEX, 1,
                cv::Scalar::all(0), 2);
    cv::line(source, {580, 350}, {580, 385}, cv::Scalar::all(0), 2);
    const auto original = source.clone();
    const auto mask = line_detection::rasterize(short_lines, source.size());
    const auto original_mask = mask.clone();
    const auto cleaned = clean_for_ocr(source, rules, mask, {cell});
    require(cv::norm(source, original, cv::NORM_INF) == 0, "Cleaning modified source");
    require(cv::norm(mask, original_mask, cv::NORM_INF) == 0, "Cleaning modified cell mask");
    for (const cv::Rect area : {cv::Rect(48, 45, 5, 400), cv::Rect(60, 38, 580, 5),
                               cv::Rect(198, 155, 5, 170)})
        require(cv::norm(cleaned(area), cv::Mat(area.size(), CV_8UC3, cv::Scalar::all(255)),
                         cv::NORM_INF) == 0, "Rule fringe survived");
    for (const cv::Rect area : {cv::Rect(54, 80, 140, 50), cv::Rect(204, 160, 70, 50),
                               cv::Rect(296, 196, 9, 54), cv::Rect(575, 345, 11, 46)})
        require(cv::norm(cleaned(area), original(area), cv::NORM_INF) == 0,
                "Adjacent text or legitimate pipe was erased");
    const auto no_rules = clean_for_ocr(source, {}, mask, {});
    require(cv::norm(no_rules, original, cv::NORM_INF) == 0,
            "Unconfirmed short strokes must remain untouched");
    // Slanted rules also need a margin, not just axis-aligned rectangles.
    cv::Mat slanted(500, 700, CV_8UC3, cv::Scalar::all(255));
    line_detection::Result slope{{{{100, 50, 107, 450}, false, -1, 2}}};
    cv::line(slanted, {100, 50}, {107, 450}, cv::Scalar::all(0), 3, cv::LINE_AA);
    const auto fixed = clean_for_ocr(slanted, slope,
                                    cv::Mat::zeros(slanted.size(), CV_8UC1), {});
    cv::Mat gray, dark;
    cv::cvtColor(fixed, gray, cv::COLOR_RGB2GRAY);
    cv::threshold(gray, dark, 200, 255, cv::THRESH_BINARY_INV);
    require(cv::countNonZero(dark) == 0, "Dark slanted rule fringe survived");
}

int main() {
    try {
        test_border_cleaning();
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
        std::unique_ptr<poppler::document> dense(poppler::document::load_from_file(merged.string()));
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
                    box.bottom() < baseline + 4, "Dense merge shifted text coordinates");
        }
        require(dp->page_rect().width() == 600 && dp->page_rect().height() == 900,
                "Dense merge changed page size");
        // Also exercise the zero/single/odd-count paths without OCR.
        bool empty_refused = false;
        try { merge_regions("dense-regions.pdf", 0, directory, "empty"); }
        catch (const std::exception&) { empty_refused = true; }
        require(empty_refused, "Empty merge accepted");
        for (size_t count : {size_t(1), size_t(3)}) {
            const auto path = merge_regions("dense-regions.pdf", count, directory,
                                            "small-" + std::to_string(count));
            std::unique_ptr<poppler::document> small(poppler::document::load_from_file(path.string()));
            std::unique_ptr<poppler::page> sp(small->create_page(0));
            require(sp->text_list().size() == count, "Single/odd merge lost text");
        }
        cv::Mat grid(900, 1200, CV_8UC3, cv::Scalar(255, 255, 255));
        for (int y : {200, 400, 600}) cv::line(grid, {100, y}, {1100, y}, {0, 0, 0}, 3);
        for (int x : {100, 1100}) cv::line(grid, {x, 200}, {x, 600}, {0, 0, 0}, 3);
        cv::line(grid, {600, 400}, {600, 600}, {0, 0, 0}, 3);
        const auto detected = line_detection::detect(grid, {0.02, true});
        const auto cells = find_cells(line_detection::rasterize(detected, grid.size()));
        require(cells.size() == 3, "Must find two ordinary cells and one merged cell");
        require(find_cells(cv::Mat::zeros(grid.size(), CV_8UC1)).empty(), "Blank page has no cells");
        auto* raster = cairo_image_surface_create(CAIRO_FORMAT_RGB24, 1200, 900);
        auto* cr = cairo_create(raster);
        cairo_set_source_rgb(cr, 1, 1, 1);
        cairo_paint(cr);
        cairo_set_source_rgb(cr, 0, 0, 0);
        cairo_set_line_width(cr, 3);
        for (int y : {200, 400, 600}) { cairo_move_to(cr, 100, y); cairo_line_to(cr, 1100, y); }
        for (int x : {100, 1100}) { cairo_move_to(cr, x, 200); cairo_line_to(cr, x, 600); }
        cairo_move_to(cr, 600, 400); cairo_line_to(cr, 600, 600); cairo_stroke(cr);
        cairo_select_font_face(cr, "DejaVu Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
        cairo_set_font_size(cr, 50);
        const auto text = [&](int x, int y, const char* value) {
            cairo_move_to(cr, x, y); cairo_show_text(cr, value);
        };
        text(100, 100, "OUTSIDE TITLE");
        text(150, 300, "MERGED HEADER");
        text(150, 520, "12345");
        text(650, 520, "67890");
        cairo_destroy(cr);
        auto* pdf = cairo_pdf_surface_create("fixture.pdf", 288, 216);
        cr = cairo_create(pdf);
        cairo_scale(cr, 72.0 / dpi, 72.0 / dpi);
        cairo_set_source_surface(cr, raster, 0, 0); cairo_paint(cr); cairo_show_page(cr);
        cairo_identity_matrix(cr); cairo_pdf_surface_set_size(pdf, 144, 216); cairo_show_page(cr);
        cairo_destroy(cr); cairo_surface_destroy(raster); cairo_surface_destroy(pdf);
        process_pdf("fixture.pdf", "eng");
        std::unique_ptr<poppler::document> source(poppler::document::load_from_file("fixture.pdf"));
        std::unique_ptr<poppler::document> result(poppler::document::load_from_file("output/text_layer_docs/fixture.pdf"));
        require(source && result && result->pages() == 2, "Page count changed");
        poppler::page_renderer renderer;
        renderer.set_image_format(poppler::image::format_rgb24);
        for (int i = 0; i < 2; ++i) {
            std::unique_ptr<poppler::page> before(source->create_page(i)), after(result->create_page(i));
            auto a = renderer.render_page(before.get(), dpi, dpi);
            auto b = renderer.render_page(after.get(), dpi, dpi);
            require(a.width() == b.width() && a.height() == b.height(), "Page dimensions changed");
            for (int y = 0; y < a.height(); ++y)
                require(std::equal(a.const_data() + y * a.bytes_per_row(),
                                   a.const_data() + y * a.bytes_per_row() + a.width() * 3,
                                   b.const_data() + y * b.bytes_per_row()), "Original appearance changed");
            const auto utf8 = after->text().to_utf8();
            const std::string content(utf8.begin(), utf8.end());
            if (i == 0) {
                std::cout << "Extracted text: " << content << '\n';
                for (const auto* expected : {"OUTSIDE", "MERGED", "12345", "67890"}) {
                    const auto first = content.find(expected);
                    require(first != std::string::npos, "OCR text missing");
                    require(content.find(expected, first + 1) == std::string::npos, "OCR text duplicated");
                }
                bool aligned = false;
                for (const auto& word : after->text_list()) {
                    const auto bytes = word.text().to_utf8();
                    if (std::string(bytes.begin(), bytes.end()) == "67890") {
                        const auto box = word.bbox();
                        aligned = box.left() > 150 && box.left() < 165 && box.top() > 110 && box.bottom() < 130;
                    }
                }
                require(aligned, "Cell text coordinates shifted");
            } else require(content.find_first_not_of(" \t\r\n\f") == std::string::npos, "Blank page changed");
        }
        bool refused = false;
        try { process_pdf("fixture.pdf", "eng"); } catch (const std::exception&) { refused = true; }
        require(refused, "Existing output overwritten");
        fs::current_path(previous); fs::remove_all(directory);
        std::cout << "All text layer tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Test failed: " << error.what() << '\n';
        return 1;
    }
}
