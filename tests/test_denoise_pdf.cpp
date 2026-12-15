#include "pdf/denoise_pdf.h"
using namespace parsing::denoise_pdf;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

int main() {
    try {
        const cv::Vec3b white(255, 255, 255);
        cv::Mat image(100, 100, CV_8UC3, cv::Scalar(255, 255, 255));
        image.at<cv::Vec3b>(0, 0) = cv::Vec3b(0, 0, 0);
        cv::rectangle(image, {10, 10, 2, 2}, cv::Scalar(80, 80, 80), cv::FILLED);
        cv::rectangle(image, {20, 20, 1, 5}, cv::Scalar(0, 0, 0), cv::FILLED);
        cv::rectangle(image, {40, 40, 20, 30}, cv::Scalar(20, 80, 150), cv::FILLED);
        for (int i = 0; i < 5; ++i) image.at<cv::Vec3b>(70 + i, 70 + i) = cv::Vec3b(0, 0, 0);
        image.at<cv::Vec3b>(90, 90) = cv::Vec3b(245, 245, 245);
        auto expected = image.clone();
        expected.at<cv::Vec3b>(0, 0) = white;
        cv::rectangle(expected, {10, 10, 2, 2}, cv::Scalar(255, 255, 255), cv::FILLED);
        const auto result = remove_noise(image);
        require(cv::norm(result, expected, cv::NORM_INF) == 0,
                "Remove only small components; preserve colors, diagonals and threshold boundary");
        require(image.at<cv::Vec3b>(0, 0) != white, "Input must not change");
        require(remove_noise(image, 5).at<cv::Vec3b>(20, 20) == white, "Area must be configurable");
        cv::Mat enclosed(240, 240, CV_8UC3, cv::Scalar(255, 255, 255));
        cv::rectangle(enclosed, {10, 10, 45, 50}, cv::Scalar(0, 0, 0), 3);
        cv::rectangle(enclosed, {25, 25, 4, 4}, cv::Scalar(0, 0, 0), cv::FILLED);
        cv::rectangle(enclosed, {10, 80, 200, 150}, cv::Scalar(0, 0, 0), 3);
        cv::rectangle(enclosed, {25, 100, 4, 4}, cv::Scalar(0, 0, 0), cv::FILLED);
        auto enclosed_expected = enclosed.clone();
        cv::rectangle(enclosed_expected, {25, 25, 4, 4}, cv::Scalar(255, 255, 255), cv::FILLED);
        require(cv::norm(remove_noise(enclosed), enclosed_expected, cv::NORM_INF) == 0,
                "Clean enclosed specks without changing outlines or dots in large table cells");
        cv::Mat blank(10, 10, CV_8UC3, cv::Scalar(255, 255, 255));
        require(cv::norm(remove_noise(blank), blank, cv::NORM_INF) == 0, "Blank page changed");
        for (const auto& options : std::vector<std::pair<int, int>>{{0, 245}, {1001, 245}, {4, 0}, {4, 256}}) {
            bool refused = false;
            try { remove_noise(image, options.first, options.second); }
            catch (const std::exception&) { refused = true; }
            require(refused, "Invalid options must be rejected");
        }
        const fs::path directory = fs::temp_directory_path() / ("denoise-test-" + std::to_string(getpid()));
        require(fs::create_directory(directory), "Cannot create test directory");
        const auto previous = fs::current_path();
        fs::current_path(directory);
        {
            Surface pdf(cairo_pdf_surface_create("fixture.pdf", 192, 240), cairo_surface_destroy);
            Context context(cairo_create(pdf.get()), cairo_destroy);
            for (int i = 0; i < 2; ++i) {
                cv::Mat page(1000, 800, CV_8UC3, cv::Scalar(255, 255, 255));
                cv::rectangle(page, {50 + i * 100, 50, 40, 40}, cv::Scalar(20, 80, 150), cv::FILLED);
                cv::rectangle(page, {400, 400, 2, 2}, cv::Scalar(0, 0, 0), cv::FILLED);
                append_page(pdf.get(), context.get(), page, 192, 240);
            }
            cairo_surface_finish(pdf.get());
            check_cairo(cairo_surface_status(pdf.get()));
        }
        require(fs::is_regular_file(directory / "fixture.pdf"), "Absolute input fixture must exist");
        require(!fs::exists("output/denoise_docs/fixture.pdf"),
                "Absolute input test requires an absent output");
        bool absolute_refused = false;
        try { process_pdf(directory / "fixture.pdf"); }
        catch (const std::runtime_error& error) {
            require(std::string(error.what()) == "Pass a relative path to an existing PDF file.",
                    "Absolute input rejected for the wrong reason");
            absolute_refused = true;
        }
        require(absolute_refused, "Absolute input must be rejected");
        require(!fs::exists("output/denoise_docs/fixture.pdf"),
                "Rejected absolute input must not create output");
        process_pdf("fixture.pdf", 16);
        std::unique_ptr<poppler::document> pdf(poppler::document::load_from_file("output/denoise_docs/fixture.pdf"));
        require(pdf && pdf->pages() == 2, "Page count changed");
        poppler::page_renderer renderer;
        renderer.set_image_format(poppler::image::format_bgr24);
        for (int i = 0; i < 2; ++i) {
            std::unique_ptr<poppler::page> page(pdf->create_page(i));
            auto rendered = renderer.render_page(page.get(), dpi, dpi);
            require(rendered.is_valid() && rendered.width() == 800 && rendered.height() == 1000,
                    "Page dimensions changed");
            cv::Mat pixels(rendered.height(), rendered.width(), CV_8UC3, rendered.data(), rendered.bytes_per_row());
            require(pixels.at<cv::Vec3b>(70, 70 + i * 100) == cv::Vec3b(20, 80, 150),
                    "Colors or page order changed");
            require(pixels.at<cv::Vec3b>(401, 401) == white, "PDF speck not removed");
        }
        bool refused = false;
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
