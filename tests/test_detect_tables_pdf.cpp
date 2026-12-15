#include "tables/detect_tables_pdf.h"
using namespace parsing::detect_tables_pdf;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

int main() {
    try {
        cv::Mat blank(1000, 800, CV_8UC3, cv::Scalar(255, 255, 255));
        require(!has_table(blank), "Blank page must not be a table");
        cv::Mat frame = blank.clone();
        cv::rectangle(frame, {100, 200}, {700, 800}, {0, 0, 0}, 3);
        require(has_table(frame), "Closed rectangle must be a table");
        cv::Mat grid = frame.clone();
        cv::line(grid, {100, 500}, {700, 500}, {0, 0, 0}, 3);
        cv::line(grid, {400, 200}, {400, 800}, {0, 0, 0}, 3);
        require(has_table(grid), "Grid must be a table");
        for (double angle : {-12.0, 12.0}) {
            cv::Mat rotated;
            const auto matrix = cv::getRotationMatrix2D({400, 500}, angle, 1);
            cv::warpAffine(frame, rotated, matrix, frame.size(), cv::INTER_LINEAR,
                           cv::BORDER_CONSTANT, cv::Scalar(255, 255, 255));
            require(has_table(rotated), "Inclined rectangle must be a table");
        }
        for (double angle : {-12.0, -5.0, -3.0, -1.0, 1.0, 3.0, 5.0, 12.0}) {
            for (int gap : {0, 1, 2, 3, 10}) {
                cv::Mat thin = blank.clone();
                cv::rectangle(thin, {100, 200}, {700, 800}, {0, 0, 0}, 1);
                if (gap) cv::rectangle(thin, {98, 198}, {100 + gap, 200 + gap},
                                       {255, 255, 255}, cv::FILLED);
                cv::Mat rotated, gray, ink;
                cv::warpAffine(thin, rotated, cv::getRotationMatrix2D({400, 500}, angle, 1),
                               thin.size(), cv::INTER_LINEAR, cv::BORDER_CONSTANT, {255, 255, 255});
                cv::cvtColor(rotated, gray, cv::COLOR_BGR2GRAY);
                cv::threshold(gray, ink, 200, 255, cv::THRESH_BINARY_INV);
                const auto closed = [](cv::Mat mask) {
                    std::vector<std::vector<cv::Point>> contours;
                    std::vector<cv::Vec4i> hierarchy;
                    cv::findContours(mask, contours, hierarchy, cv::RETR_TREE, cv::CHAIN_APPROX_SIMPLE);
                    return std::any_of(hierarchy.begin(), hierarchy.end(), [](const cv::Vec4i& h) { return h[3] >= 0; });
                };
                require(closed(ink) == (gap == 0), "Thin frame fixture topology is incorrect");
                const auto geometry = line_detection::detect(rotated, {0.02, true});
                require(closed(line_detection::rasterize(geometry, thin.size())) == (gap == 0),
                        "Geometry must preserve supported thin corners but not close broken corners");
                require(has_table(rotated) == (gap == 0), "Thin inclined frame classification failed");
            }
        }
        cv::Mat open = frame.clone();
        cv::rectangle(open, {300, 180}, {500, 220}, {255, 255, 255}, cv::FILLED);
        require(!has_table(open), "Open frame must not be a table");
        cv::Mat lines = blank.clone();
        cv::line(lines, {100, 200}, {700, 200}, {0, 0, 0}, 3);
        cv::line(lines, {100, 800}, {700, 800}, {0, 0, 0}, 3);
        cv::line(lines, {80, 230}, {80, 770}, {0, 0, 0}, 3);
        cv::line(lines, {720, 230}, {720, 770}, {0, 0, 0}, 3);
        require(!has_table(lines), "Disconnected lines must not be a table");
        cv::Mat ellipse = blank.clone();
        cv::ellipse(ellipse, {400, 500}, {250, 300}, 0, 0, 360, {0, 0, 0}, 3);
        require(!has_table(ellipse), "Ellipse must not be a table");
        const fs::path directory = fs::temp_directory_path() /
                                  ("detect-tables-test-" + std::to_string(getpid()));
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
        require(fs::is_regular_file(directory / "fixture.pdf"), "Absolute input fixture must exist");
        require(!fs::exists("output/detect_tables_docs/fixture.pdf"),
                "Absolute input test requires an absent output");
        bool absolute_refused = false;
        try { process_pdf(directory / "fixture.pdf"); }
        catch (const std::runtime_error& error) {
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
            cv::Mat image(rendered.height(), rendered.width(), CV_8UC3,
                          rendered.data(), rendered.bytes_per_row());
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
        try { process_pdf("fixture.pdf"); } catch (const std::exception&) { refused = true; }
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
