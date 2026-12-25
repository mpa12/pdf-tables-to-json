#include "pdf/pdf_enhance_contrast.h"
#include "support/working_directory.h"
#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <fstream>
#include <iterator>

using namespace parsing::contrast_pdf;

namespace {

class ContrastPdf : public testing::Test {
  protected:
    test_support::WorkingDirectory working_directory;

    void SetUp() override {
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
    }
};

TEST_F(ContrastPdf, RejectsUnrepresentablePageBeforePublication) {
    Surface pdf(cairo_pdf_surface_create("large.pdf", 12000, 12000), cairo_surface_destroy);
    cairo_surface_show_page(pdf.get());
    cairo_surface_finish(pdf.get());
    check_cairo(cairo_surface_status(pdf.get()));
    EXPECT_THAT([] { process_pdf("large.pdf"); }, testing::ThrowsMessage<std::runtime_error>(
                                                      testing::HasSubstr("raster dimensions")));
    EXPECT_FALSE(fs::exists("output/contrast_docs/large.pdf"));
}

TEST_F(ContrastPdf, RejectsAbsoluteInputWithoutOutput) {
    ASSERT_TRUE(fs::is_regular_file(fs::current_path() / "fixture.pdf"))
        << "Absolute input fixture must exist";
    ASSERT_FALSE(fs::exists("output/contrast_docs/fixture.pdf"))
        << "Absolute input test requires an absent output";
    EXPECT_THAT([&] { process_pdf(fs::absolute("fixture.pdf")); },
                testing::ThrowsMessage<std::runtime_error>(
                    testing::StrEq("Pass a relative path to an existing PDF file.")));
    ASSERT_FALSE(fs::exists("output/contrast_docs/fixture.pdf"))
        << "Rejected absolute input must not create output";
}

TEST_F(ContrastPdf, PreservesPagesAndTransformsContent) {
    process_pdf("fixture.pdf");
    std::unique_ptr<poppler::document> result(
        poppler::document::load_from_file("output/contrast_docs/fixture.pdf"));
    ASSERT_NE(result, nullptr);
    ASSERT_EQ(result->pages(), 3) << "Output must preserve page count";
    poppler::page_renderer renderer;
    renderer.set_image_format(poppler::image::format_bgr24);
    for (int i = 0; i < 3; ++i) {
        std::unique_ptr<poppler::page> page(result->create_page(i));
        ASSERT_NE(page, nullptr);
        auto rendered = renderer.render_page(page.get(), dpi, dpi);
        ASSERT_TRUE(rendered.is_valid()) << "Output page must render";
        ASSERT_TRUE(rendered.width() == 800 && rendered.height() == 1000) << "Page size changed";
        cv::Mat image(rendered.height(), rendered.width(), CV_8UC3, rendered.data(),
                      rendered.bytes_per_row());
        EXPECT_TRUE(image.at<cv::Vec3b>(70, 70 + i * 100) == cv::Vec3b(0, 0, 0))
            << "Dark content or page order changed";
        EXPECT_TRUE(image.at<cv::Vec3b>(450, 350) == cv::Vec3b(255, 255, 255))
            << "Light content must become white";
    }
}

TEST_F(ContrastPdf, RejectsExistingOutput) {
    const fs::path output = "output/contrast_docs/fixture.pdf";
    const std::string sentinel = "existing output must survive\n";
    fs::create_directories(output.parent_path());
    {
        std::ofstream file(output, std::ios::binary);
        file << sentinel;
        file.close();
        ASSERT_TRUE(file.good());
    }
    EXPECT_THROW(process_pdf("fixture.pdf"), std::exception);
    std::ifstream file(output, std::ios::binary);
    ASSERT_TRUE(file.is_open());
    EXPECT_EQ(std::string(std::istreambuf_iterator<char>(file), {}), sentinel);
}

} // namespace
