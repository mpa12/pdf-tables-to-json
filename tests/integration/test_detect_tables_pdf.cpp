#include "tables/detect_tables_pdf.h"
using namespace parsing::detect_tables_pdf;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

int main() {
    try {
        cv::Mat blank(1000, 800, CV_8UC3, cv::Scalar(255, 255, 255));
        cv::Mat frame = blank.clone();
        cv::rectangle(frame, {100, 200}, {700, 800}, {0, 0, 0}, 3);
        cv::Mat lines = blank.clone();
        cv::line(lines, {100, 200}, {700, 200}, {0, 0, 0}, 3);
        cv::line(lines, {100, 800}, {700, 800}, {0, 0, 0}, 3);
        cv::line(lines, {80, 230}, {80, 770}, {0, 0, 0}, 3);
        cv::line(lines, {720, 230}, {720, 770}, {0, 0, 0}, 3);
        const fs::path directory =
            fs::temp_directory_path() / ("detect-tables-test-" + std::to_string(getpid()));
        require(fs::create_directory(directory), "Cannot create test directory");
        const auto previous = fs::current_path();
        fs::current_path(directory);
        {
            Surface pdf(cairo_pdf_surface_create("fixture.pdf", 192, 240), cairo_surface_destroy);
            Context context(cairo_create(pdf.get()), cairo_destroy);
            for (const auto& image : {frame, blank, lines}) {
                append_page(pdf.get(), context.get(), image, 192, 240);
            }
            cairo_surface_finish(pdf.get());
            check_cairo(cairo_surface_status(pdf.get()));
        }
        require(fs::is_regular_file(directory / "fixture.pdf"),
                "Absolute input fixture must exist");
        require(!fs::exists("output/detect_tables_docs/fixture.pdf"),
                "Absolute input test requires an absent output");
        bool absolute_refused = false;
        try {
            process_pdf(directory / "fixture.pdf");
        } catch (const std::runtime_error& error) {
            require(std::string(error.what()) == "Pass a relative path to an existing PDF file.",
                    "Absolute input rejected for the wrong reason");
            absolute_refused = true;
        }
        require(absolute_refused, "Absolute input must be rejected");
        require(!fs::exists("output/detect_tables_docs/fixture.pdf"),
                "Rejected absolute input must not create output");
        process_pdf("fixture.pdf");
        std::unique_ptr<poppler::document> result(
            poppler::document::load_from_file("output/detect_tables_docs/fixture.pdf"));
        require(result && result->pages() == 1, "Output must contain only the table page");
        poppler::page_renderer renderer;
        renderer.set_image_format(poppler::image::format_bgr24);
        for (int i = 0; i < result->pages(); ++i) {
            std::unique_ptr<poppler::page> page(result->create_page(i));
            require(std::abs(page->page_rect().width() - 192) < 0.3,
                    "Page width must be preserved");
            auto rendered = renderer.render_page(page.get(), 100, 100);
            cv::Mat image(rendered.height(), rendered.width(), CV_8UC3, rendered.data(),
                          rendered.bytes_per_row());
            int red = 0;
            for (int y = 0; y < image.rows; ++y) {
                for (int x = 0; x < image.cols; ++x) {
                    const auto p = image.at<cv::Vec3b>(y, x);
                    if (p[2] > 180 && p[1] < 100 && p[0] < 100) ++red;
                }
            }
            require(red == 0, "Output must not contain a stamp");
            require(has_table(image), "Retained page must contain a table");
        }
        bool refused = false;
        try {
            process_pdf("fixture.pdf");
        } catch (const std::exception&) {
            refused = true;
        }
        require(refused, "Existing output must not be overwritten");
        {
            Surface pdf(cairo_pdf_surface_create("empty.pdf", 192, 240), cairo_surface_destroy);
            Context context(cairo_create(pdf.get()), cairo_destroy);
            append_page(pdf.get(), context.get(), blank, 192, 240);
            cairo_surface_finish(pdf.get());
            check_cairo(cairo_surface_status(pdf.get()));
        }
        process_pdf("empty.pdf");
        require(!fs::exists("output/detect_tables_docs/empty.pdf"),
                "No output must be created when all pages are removed");
        for (const auto& entry : fs::directory_iterator("output/detect_tables_docs")) {
            require(entry.path().filename() == "fixture.pdf", "Temporary output must be removed");
        }
        fs::current_path(previous);
        fs::remove_all(directory);
        std::cout << "All table detection tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Test failed: " << error.what() << '\n';
        return 1;
    }
}
