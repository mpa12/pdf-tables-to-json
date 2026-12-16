#include "pdf/pdf_highlight_lines.h"
#include "support/working_directory.h"
#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <fstream>
#include <iterator>

using namespace parsing::red_lines_pdf;

namespace {

class RedLinesPdf : public testing::Test {
  protected:
    test_support::WorkingDirectory working_directory;

    void SetUp() override {
        cv::Mat image(1000, 800, CV_8UC3, cv::Scalar(255, 255, 255));
        cv::line(image, {100, 100}, {700, 100}, cv::Scalar(0, 0, 0), 3);
        cv::line(image, {100, 200}, {100, 800}, cv::Scalar(0, 0, 0), 3);
        cv::line(image, {200, 300}, {700, 400}, cv::Scalar(0, 0, 0), 5);
        cv::line(image, {400, 600}, {450, 600}, cv::Scalar(0, 0, 0), 3);
        cv::Mat blank(1000, 800, CV_8UC3, cv::Scalar(255, 255, 255));
        fs::create_directory("input");
        {
            Surface pdf(cairo_pdf_surface_create("input/fixture.pdf", 192, 240),
                        cairo_surface_destroy);
            Context context(cairo_create(pdf.get()), cairo_destroy);
            append_page(pdf.get(), context.get(), image, 192, 240);
            append_page(pdf.get(), context.get(), blank, 192, 240);
            cairo_surface_finish(pdf.get());
            check_cairo(cairo_surface_status(pdf.get()));
        }
    }
};

TEST_F(RedLinesPdf, RejectsAbsoluteInputWithoutOutput) {
    ASSERT_TRUE(fs::is_regular_file(fs::current_path() / "input/fixture.pdf"))
        << "Absolute input fixture must exist";
    ASSERT_FALSE(fs::exists("output/red_lines/fixture.pdf"))
        << "Absolute input test requires an absent output";
    EXPECT_THAT([&] { process_pdf(fs::absolute("input/fixture.pdf")); },
                testing::ThrowsMessage<std::runtime_error>(
                    testing::StrEq("Pass a relative path to an existing PDF file.")));
    ASSERT_FALSE(fs::exists("output/red_lines/fixture.pdf"))
        << "Rejected absolute input must not create output";
}

TEST_F(RedLinesPdf, PreservesPagesAndTransformsContent) {
    const cv::Vec3b red(0, 0, 255), black(0, 0, 0), white(255, 255, 255);
    process_pdf("input/fixture.pdf");
    std::unique_ptr<poppler::document> result(
        poppler::document::load_from_file("output/red_lines/fixture.pdf"));
    ASSERT_NE(result, nullptr);
    ASSERT_EQ(result->pages(), 2) << "Output must preserve name and page count";
    poppler::page_renderer renderer;
    renderer.set_image_format(poppler::image::format_bgr24);
    for (int i = 0; i < 2; ++i) {
        std::unique_ptr<poppler::page> page(result->create_page(i));
        ASSERT_NE(page, nullptr);
        auto rendered = renderer.render_page(page.get(), dpi, dpi);
        ASSERT_TRUE(rendered.is_valid()) << "Output page must render";
        ASSERT_TRUE(rendered.width() == 800 && rendered.height() == 1000) << "Page size changed";
        cv::Mat pixels(rendered.height(), rendered.width(), CV_8UC3, rendered.data(),
                       rendered.bytes_per_row());
        EXPECT_TRUE(pixels.at<cv::Vec3b>(100, 400) == (i == 0 ? red : white))
            << "Red color or page order changed";
        EXPECT_TRUE(pixels.at<cv::Vec3b>(600, 425) == (i == 0 ? black : white))
            << "Unselected content changed";
    }
}

TEST_F(RedLinesPdf, RejectsExistingOutput) {
    const fs::path output = "output/red_lines/fixture.pdf";
    const std::string sentinel = "existing output must survive\n";
    fs::create_directories(output.parent_path());
    {
        std::ofstream file(output, std::ios::binary);
        file << sentinel;
        file.close();
        ASSERT_TRUE(file.good());
    }
    EXPECT_THROW(process_pdf("input/fixture.pdf"), std::exception);
    std::ifstream file(output, std::ios::binary);
    ASSERT_TRUE(file.is_open());
    EXPECT_EQ(std::string(std::istreambuf_iterator<char>(file), {}), sentinel);
}

TEST_F(RedLinesPdf, RejectsMissingInput) {
    EXPECT_THROW(process_pdf("missing.pdf"), std::exception);
}

} // namespace
