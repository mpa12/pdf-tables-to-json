#include "pdf/red_lines_pdf.h"
using namespace parsing::red_lines_pdf;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

int main() {
    try {
        cv::Mat image(1000, 800, CV_8UC3, cv::Scalar(255, 255, 255));
        cv::line(image, {100, 100}, {700, 100}, cv::Scalar(0, 0, 0), 3);
        cv::line(image, {100, 200}, {100, 800}, cv::Scalar(0, 0, 0), 3);
        cv::line(image, {200, 300}, {700, 400}, cv::Scalar(0, 0, 0), 5);
        cv::line(image, {400, 600}, {450, 600}, cv::Scalar(0, 0, 0), 3);
        const auto highlighted = highlight_lines(image);
        const cv::Vec3b red(0, 0, 255), black(0, 0, 0), white(255, 255, 255);
        require(highlighted.at<cv::Vec3b>(100, 400) == red, "Horizontal line must be red");
        require(highlighted.at<cv::Vec3b>(500, 100) == red, "Vertical line must be red");
        require(highlighted.at<cv::Vec3b>(350, 450) == red, "Inclined line must be red");
        require(highlighted.at<cv::Vec3b>(600, 425) == black, "Short line must stay unchanged");
        require(highlighted.at<cv::Vec3b>(900, 700) == white, "Background must stay unchanged");
        require(image.at<cv::Vec3b>(100, 400) == black, "Source image must not change");
        cv::Mat blank(1000, 800, CV_8UC3, cv::Scalar(255, 255, 255));
        require(cv::norm(blank, highlight_lines(blank), cv::NORM_INF) == 0,
                "Page without lines must stay unchanged");

        const fs::path directory = fs::temp_directory_path() /
                                   ("red-lines-test-" + std::to_string(getpid()));
        require(fs::create_directory(directory), "Cannot create test directory");
        const auto previous = fs::current_path();
        fs::current_path(directory);
        fs::create_directory("input");
        {
            Surface pdf(cairo_pdf_surface_create("input/fixture.pdf", 192, 240), cairo_surface_destroy);
            Context context(cairo_create(pdf.get()), cairo_destroy);
            append_page(pdf.get(), context.get(), image, 192, 240);
            append_page(pdf.get(), context.get(), blank, 192, 240);
            cairo_surface_finish(pdf.get());
            check_cairo(cairo_surface_status(pdf.get()));
        }
        require(fs::is_regular_file(directory / "input/fixture.pdf"), "Absolute input fixture must exist");
        require(!fs::exists("output/red_lines/fixture.pdf"),
                "Absolute input test requires an absent output");
        bool absolute_refused = false;
        try { process_pdf(directory / "input/fixture.pdf"); }
        catch (const std::runtime_error& error) {
            require(std::string(error.what()) == "Pass a relative path to an existing PDF file.",
                    "Absolute input rejected for the wrong reason");
            absolute_refused = true;
        }
        require(absolute_refused, "Absolute input path must be rejected");
        require(!fs::exists("output/red_lines/fixture.pdf"),
                "Rejected absolute input must not create output");
        process_pdf("input/fixture.pdf");
        std::unique_ptr<poppler::document> result(
            poppler::document::load_from_file("output/red_lines/fixture.pdf"));
        require(result && result->pages() == 2, "Output must preserve name and page count");
        poppler::page_renderer renderer;
        renderer.set_image_format(poppler::image::format_bgr24);
        for (int i = 0; i < 2; ++i) {
            std::unique_ptr<poppler::page> page(result->create_page(i));
            auto rendered = renderer.render_page(page.get(), dpi, dpi);
            require(rendered.is_valid(), "Output page must render");
            require(rendered.width() == 800 && rendered.height() == 1000, "Page size changed");
            cv::Mat pixels(rendered.height(), rendered.width(), CV_8UC3,
                           rendered.data(), rendered.bytes_per_row());
            require(pixels.at<cv::Vec3b>(100, 400) == (i == 0 ? red : white),
                    "Red color or page order changed");
            require(pixels.at<cv::Vec3b>(600, 425) == (i == 0 ? black : white),
                    "Unselected content changed");
        }
        bool refused = false;
        try { process_pdf("input/fixture.pdf"); } catch (const std::exception&) { refused = true; }
        require(refused, "Existing output must not be overwritten");
        refused = false;
        try { process_pdf("missing.pdf"); } catch (const std::exception&) { refused = true; }
        require(refused, "Missing input must be rejected");
        fs::current_path(previous);
        fs::remove_all(directory);
        std::cout << "All tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Test failed: " << error.what() << '\n';
        return 1;
    }
}
