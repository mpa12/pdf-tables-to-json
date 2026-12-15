#include "pdf/contrast_pdf.h"
using namespace parsing::contrast_pdf;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

int main() {
    try {
        cv::Mat ramp(1, 256, CV_8UC3);
        for (int x = 0; x < 256; ++x) ramp.at<cv::Vec3b>(0, x) = cv::Vec3b(x, x, x);
        for (int threshold : {0, 100, 180, 255}) {
            const auto result = remove_low_contrast(ramp, threshold);
            for (int x = 0; x < 256; ++x) {
                require(result.at<unsigned char>(0, x) == (x >= threshold ? 255 : 0),
                        "Threshold boundary failed");
            }
        }
        cv::Mat colors(1, 2, CV_8UC3);
        colors.at<cv::Vec3b>(0, 0) = cv::Vec3b(0, 0, 255);
        colors.at<cv::Vec3b>(0, 1) = cv::Vec3b(0, 255, 255);
        const auto binary = remove_low_contrast(colors, 180);
        require(binary.at<unsigned char>(0, 0) == 0 && binary.at<unsigned char>(0, 1) == 255,
                "Convert to grayscale before thresholding");
        bool refused = false;
        try { remove_low_contrast(ramp, 256); } catch (const std::exception&) { refused = true; }
        require(refused, "Invalid threshold must be rejected");

        const fs::path directory = fs::temp_directory_path() /
                                   ("contrast-test-" + std::to_string(getpid()));
        require(fs::create_directory(directory), "Cannot create test directory");
        const auto previous = fs::current_path();
        fs::current_path(directory);
        {
            Surface pdf(cairo_pdf_surface_create("fixture.pdf", 192, 240), cairo_surface_destroy);
            Context context(cairo_create(pdf.get()), cairo_destroy);
            for (int i = 0; i < 3; ++i) {
                cv::Mat page(1000, 800, CV_8UC1, cv::Scalar(255));
                cv::rectangle(page, {50 + i * 100, 50, 40, 40}, cv::Scalar(60), cv::FILLED);
                cv::rectangle(page, {300, 400, 100, 100}, cv::Scalar(210), cv::FILLED);
                append_page(pdf.get(), context.get(), page, 192, 240);
            }
            cairo_surface_finish(pdf.get());
            check_cairo(cairo_surface_status(pdf.get()));
        }
        require(fs::is_regular_file(directory / "fixture.pdf"), "Absolute input fixture must exist");
        require(!fs::exists("output/contrast_docs/fixture.pdf"),
                "Absolute input test requires an absent output");
        bool absolute_refused = false;
        try { process_pdf(directory / "fixture.pdf"); }
        catch (const std::runtime_error& error) {
            require(std::string(error.what()) == "Pass a relative path to an existing PDF file.",
                    "Absolute input rejected for the wrong reason");
            absolute_refused = true;
        }
        require(absolute_refused, "Absolute input path must be rejected");
        require(!fs::exists("output/contrast_docs/fixture.pdf"),
                "Rejected absolute input must not create output");
        process_pdf("fixture.pdf");
        std::unique_ptr<poppler::document> result(
            poppler::document::load_from_file("output/contrast_docs/fixture.pdf"));
        require(result && result->pages() == 3, "Output must preserve page count");
        poppler::page_renderer renderer;
        renderer.set_image_format(poppler::image::format_bgr24);
        for (int i = 0; i < 3; ++i) {
            std::unique_ptr<poppler::page> page(result->create_page(i));
            auto rendered = renderer.render_page(page.get(), dpi, dpi);
            require(rendered.is_valid(), "Output page must render");
            require(rendered.width() == 800 && rendered.height() == 1000, "Page size changed");
            cv::Mat image(rendered.height(), rendered.width(), CV_8UC3,
                          rendered.data(), rendered.bytes_per_row());
            require(image.at<cv::Vec3b>(70, 70 + i * 100) == cv::Vec3b(0, 0, 0),
                    "Dark content or page order changed");
            require(image.at<cv::Vec3b>(450, 350) == cv::Vec3b(255, 255, 255),
                    "Light content must become white");
        }
        refused = false;
        try { process_pdf("fixture.pdf"); } catch (const std::exception&) { refused = true; }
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
