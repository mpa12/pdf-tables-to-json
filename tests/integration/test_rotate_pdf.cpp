#include "pdf/rotate_pdf.h"
using namespace parsing::rotate_pdf;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

int main() {
    try {
        cv::Mat blank(1000, 800, CV_8UC3, cv::Scalar(255, 255, 255));
        const fs::path directory =
            fs::temp_directory_path() / ("rotate-pdf-test-" + std::to_string(getpid()));
        fs::create_directory(directory);
        const auto previous = fs::current_path();
        fs::current_path(directory);
        {
            Surface pdf(cairo_pdf_surface_create("fixture.pdf", 192, 240), cairo_surface_destroy);
            Context context(cairo_create(pdf.get()), cairo_destroy);
            for (int i = 0; i < 3; ++i) {
                cv::Mat page = blank.clone();
                if (i != 1) {
                    cv::line(page, {100, 450}, {700, 500}, {0, 0, 0}, 3);
                }
                append_page(pdf.get(), context.get(), page, 192, 240);
            }
            cairo_surface_finish(pdf.get());
            check_cairo(cairo_surface_status(pdf.get()));
        }
        process_pdf("fixture.pdf");
        std::unique_ptr<poppler::document> result(
            poppler::document::load_from_file("output/rotated_docs/fixture.pdf"));
        require(result && result->pages() == 3, "Output must preserve page count");
        std::unique_ptr<poppler::page> first(result->create_page(0));
        std::unique_ptr<poppler::page> middle(result->create_page(1));
        require(first->page_rect().width() > middle->page_rect().width(),
                "Blank page must remain in its original position without rotation");
        bool refused = false;
        try {
            process_pdf("fixture.pdf");
        } catch (const std::exception&) {
            refused = true;
        }
        require(refused, "Existing output must not be overwritten");
        fs::current_path(previous);
        fs::remove_all(directory);
        std::cout << "All tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Test failed: " << error.what() << '\n';
        return 1;
    }
}
