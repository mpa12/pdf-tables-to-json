#include "pdf/denoise_pdf.h"
#include "support/working_directory.h"
#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <fstream>
#include <iterator>

using namespace parsing::denoise_pdf;

namespace {

class DenoisePdf : public testing::Test {
  protected:
    test_support::WorkingDirectory working_directory;

    void SetUp() override {
        {
            Surface pdf(cairo_pdf_surface_create("fixture.pdf", 192, 240), cairo_surface_destroy);
            Context context(cairo_create(pdf.get()), cairo_destroy);
            for (int i = 0; i < 2; ++i) {
                cv::Mat page(1000, 800, CV_8UC3, cv::Scalar(255, 255, 255));
                cv::rectangle(page, {50 + i * 100, 50, 40, 40}, cv::Scalar(20, 80, 150),
                              cv::FILLED);
                cv::rectangle(page, {400, 400, 2, 2}, cv::Scalar(0, 0, 0), cv::FILLED);
                append_page(pdf.get(), context.get(), page, 192, 240);
            }
            cairo_surface_finish(pdf.get());
            check_cairo(cairo_surface_status(pdf.get()));
        }
    }
};

TEST_F(DenoisePdf, RejectsAbsoluteInputWithoutOutput) {
    ASSERT_TRUE(fs::is_regular_file(fs::current_path() / "fixture.pdf"))
        << "Absolute input fixture must exist";
    ASSERT_FALSE(fs::exists("output/denoise_docs/fixture.pdf"))
        << "Absolute input test requires an absent output";
    EXPECT_THAT([&] { process_pdf(fs::absolute("fixture.pdf")); },
                testing::ThrowsMessage<std::runtime_error>(
                    testing::StrEq("Pass a relative path to an existing PDF file.")));
    ASSERT_FALSE(fs::exists("output/denoise_docs/fixture.pdf"))
        << "Rejected absolute input must not create output";
}

TEST_F(DenoisePdf, PreservesPagesAndTransformsContent) {
    const cv::Vec3b white(255, 255, 255);
    process_pdf("fixture.pdf", 16);
    std::unique_ptr<poppler::document> pdf(
        poppler::document::load_from_file("output/denoise_docs/fixture.pdf"));
    ASSERT_NE(pdf, nullptr);
    ASSERT_EQ(pdf->pages(), 2) << "Page count changed";
    poppler::page_renderer renderer;
    renderer.set_image_format(poppler::image::format_bgr24);
    for (int i = 0; i < 2; ++i) {
        std::unique_ptr<poppler::page> page(pdf->create_page(i));
        ASSERT_NE(page, nullptr);
        auto rendered = renderer.render_page(page.get(), dpi, dpi);
        ASSERT_TRUE(rendered.is_valid() && rendered.width() == 800 && rendered.height() == 1000)
            << "Page dimensions changed";
        cv::Mat pixels(rendered.height(), rendered.width(), CV_8UC3, rendered.data(),
                       rendered.bytes_per_row());
        EXPECT_TRUE(pixels.at<cv::Vec3b>(70, 70 + i * 100) == cv::Vec3b(20, 80, 150))
            << "Colors or page order changed";
        EXPECT_TRUE(pixels.at<cv::Vec3b>(401, 401) == white) << "PDF speck not removed";
    }
}

TEST_F(DenoisePdf, RejectsExistingOutput) {
    const fs::path output = "output/denoise_docs/fixture.pdf";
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
