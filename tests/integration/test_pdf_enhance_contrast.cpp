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

TEST_F(ContrastPdf, RejectsInvalidDocumentBeforeCreatingOutputDirectory) {
    std::ofstream("invalid.pdf") << "not a PDF";
    EXPECT_THAT([] { process_pdf("invalid.pdf"); },
                testing::ThrowsMessage<std::runtime_error>(
                    testing::StrEq("Cannot open PDF: invalid, empty, or password protected.")));
    EXPECT_FALSE(fs::exists("output/contrast_docs"));
}

TEST_F(ContrastPdf, SizesOddPagesFromRenderedPixelsAndHonorsRowPadding) {
    Surface pdf(cairo_pdf_surface_create("odd.pdf", 1, 1), cairo_surface_destroy);
    Context context(cairo_create(pdf.get()), cairo_destroy);
    // Neither page is an exact multiple of the pixel size at 300 DPI.
    for (const auto size : {cv::Size(401, 303), cv::Size(303, 401)}) {
        cv::Mat image(size, CV_8UC3, cv::Scalar(255, 255, 255));
        cv::rectangle(image, {40, 240, 40, 40}, cv::Scalar(255, 255, 0), cv::FILLED);
        append_page(pdf.get(), context.get(), image, (size.width + 0.1) * 72 / 300,
                    (size.height + 0.1) * 72 / 300);
    }
    cairo_surface_finish(pdf.get());
    check_cairo(cairo_surface_status(pdf.get()));
    process_pdf("odd.pdf");
    std::unique_ptr<poppler::document> result(
        poppler::document::load_from_file("output/contrast_docs/odd.pdf"));
    ASSERT_NE(result, nullptr);
    ASSERT_EQ(result->pages(), 2);
    poppler::page_renderer renderer;
    renderer.set_image_format(poppler::image::format_bgr24);
    for (int i = 0; i < 2; ++i) {
        std::unique_ptr<poppler::page> page(result->create_page(i));
        ASSERT_NE(page, nullptr);
        const int width = i == 0 ? 401 : 303;
        const int height = i == 0 ? 303 : 401;
        EXPECT_NEAR(page->page_rect().width(), width * 72.0 / 300, 1e-5);
        EXPECT_NEAR(page->page_rect().height(), height * 72.0 / 300, 1e-5);
        auto rendered = renderer.render_page(page.get(), 300, 300);
        ASSERT_TRUE(rendered.is_valid());
        ASSERT_EQ(rendered.width(), width);
        ASSERT_EQ(rendered.height(), height);
        const cv::Mat image(height, width, CV_8UC3, rendered.data(), rendered.bytes_per_row());
        EXPECT_EQ(image.at<cv::Vec3b>(260, 60), cv::Vec3b(0, 0, 0));
        EXPECT_EQ(image.at<cv::Vec3b>(260, 180), cv::Vec3b(255, 255, 255));
    }
}

TEST_F(ContrastPdf, RejectsUnrepresentablePageBeforePublication) {
    Surface pdf(cairo_pdf_surface_create("large.pdf", 12000, 12000), cairo_surface_destroy);
    cairo_surface_show_page(pdf.get());
    cairo_surface_finish(pdf.get());
    check_cairo(cairo_surface_status(pdf.get()));
    EXPECT_THAT([] { process_pdf("large.pdf"); }, testing::ThrowsMessage<std::runtime_error>(
                                                      testing::HasSubstr("raster dimensions")));
    EXPECT_FALSE(fs::exists("output/contrast_docs/large.pdf"));
}

TEST_F(ContrastPdf, RemovesUnfinishedRasterAfterAPageCallbackThrows) {
    const fs::path output = "output/partial.pdf";
    int appended = 0;
    const auto fail_second = [&](const cv::Mat& image, int page, int,
                                 const parsing::pdf::AppendRaster& append) {
        if (page == 2) throw std::logic_error("page callback");
        append(image);
        ++appended;
    };
    EXPECT_THROW(parsing::pdf::transform_pdf("fixture.pdf", output, 72, fail_second),
                 std::logic_error);
    EXPECT_EQ(appended, 1);
    EXPECT_TRUE(fs::is_empty(output.parent_path()));
}

TEST_F(ContrastPdf, PreservesDanglingLinkCreatedAfterOutputPreflight) {
    const fs::path output = "output/result.pdf";
    const auto publish_conflict = [&](const cv::Mat& image, int page, int count,
                                      const parsing::pdf::AppendRaster& append) {
        append(image);
        if (page == count) fs::create_symlink("absent.pdf", output);
    };
    EXPECT_THAT([&] { parsing::pdf::transform_pdf("fixture.pdf", output, 72, publish_conflict); },
                testing::Throws<fs::filesystem_error>(
                    testing::Property(&fs::filesystem_error::code,
                                      testing::Eq(std::make_error_code(std::errc::file_exists)))));
    ASSERT_TRUE(fs::is_symlink(output));
    EXPECT_EQ(fs::read_symlink(output), "absent.pdf");
    EXPECT_FALSE(fs::exists(output));
    EXPECT_EQ(std::distance(fs::directory_iterator(output.parent_path()), fs::directory_iterator()),
              1);
}

TEST(RasterWriter, ReportsCairoWriteFailureDuringPageAppend) {
    const auto reject = [](void*, const unsigned char*, unsigned int) {
        return CAIRO_STATUS_WRITE_ERROR;
    };
    Surface surface(cairo_pdf_surface_create_for_stream(reject, nullptr, 64, 64),
                    cairo_surface_destroy);
    Context context(cairo_create(surface.get()), cairo_destroy);
    ASSERT_EQ(cairo_status(context.get()), CAIRO_STATUS_SUCCESS);
    const cv::Mat image(64, 64, CV_8U, cv::Scalar(100));
    EXPECT_THROW(append_page(surface.get(), context.get(), image, 64, 64), std::runtime_error);
    EXPECT_EQ(cairo_surface_status(surface.get()), CAIRO_STATUS_WRITE_ERROR);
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
