#include "support/working_directory.h"
#include "tables/pdf_filter_table_pages.h"
#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <fstream>
#include <iterator>

using namespace parsing::detect_tables_pdf;

namespace {

class DetectTablesPdf : public testing::Test {
  protected:
    test_support::WorkingDirectory working_directory;

    void SetUp() override {
        cv::Mat blank(1000, 800, CV_8UC3, cv::Scalar(255, 255, 255));
        cv::Mat frame = blank.clone();
        cv::rectangle(frame, {100, 200}, {700, 800}, {0, 0, 0}, 3);
        cv::Mat lines = blank.clone();
        cv::line(lines, {100, 200}, {700, 200}, {0, 0, 0}, 3);
        cv::line(lines, {100, 800}, {700, 800}, {0, 0, 0}, 3);
        cv::line(lines, {80, 230}, {80, 770}, {0, 0, 0}, 3);
        cv::line(lines, {720, 230}, {720, 770}, {0, 0, 0}, 3);
        {
            Surface pdf(cairo_pdf_surface_create("fixture.pdf", 192, 240), cairo_surface_destroy);
            Context context(cairo_create(pdf.get()), cairo_destroy);
            for (const auto& image : {frame, blank, lines}) {
                append_page(pdf.get(), context.get(), image, 192, 240);
            }
            cairo_surface_finish(pdf.get());
            check_cairo(cairo_surface_status(pdf.get()));
        }
    }
};

TEST_F(DetectTablesPdf, RejectsAbsoluteInputWithoutOutput) {
    ASSERT_TRUE(fs::is_regular_file(fs::current_path() / "fixture.pdf"))
        << "Absolute input fixture must exist";
    ASSERT_FALSE(fs::exists("output/detect_tables_docs/fixture.pdf"))
        << "Absolute input test requires an absent output";
    EXPECT_THAT([&] { process_pdf(fs::absolute("fixture.pdf")); },
                testing::ThrowsMessage<std::runtime_error>(
                    testing::StrEq("Pass a relative path to an existing PDF file.")));
    ASSERT_FALSE(fs::exists("output/detect_tables_docs/fixture.pdf"))
        << "Rejected absolute input must not create output";
}

TEST_F(DetectTablesPdf, PreservesPagesAndTransformsContent) {
    process_pdf("fixture.pdf");
    std::unique_ptr<poppler::document> result(
        poppler::document::load_from_file("output/detect_tables_docs/fixture.pdf"));
    ASSERT_NE(result, nullptr);
    ASSERT_EQ(result->pages(), 1) << "Output must contain only the table page";
    poppler::page_renderer renderer;
    renderer.set_image_format(poppler::image::format_bgr24);
    for (int i = 0; i < result->pages(); ++i) {
        std::unique_ptr<poppler::page> page(result->create_page(i));
        ASSERT_NE(page, nullptr);
        EXPECT_LT(std::abs(page->page_rect().width() - 192), 0.3) << "Page width must be preserved";
        auto rendered = renderer.render_page(page.get(), 100, 100);
        ASSERT_TRUE(rendered.is_valid());
        cv::Mat image(rendered.height(), rendered.width(), CV_8UC3, rendered.data(),
                      rendered.bytes_per_row());
        int red = 0;
        for (int y = 0; y < image.rows; ++y) {
            for (int x = 0; x < image.cols; ++x) {
                const auto p = image.at<cv::Vec3b>(y, x);
                if (p[2] > 180 && p[1] < 100 && p[0] < 100) ++red;
            }
        }
        EXPECT_EQ(red, 0) << "Output must not contain a stamp";
        EXPECT_TRUE(has_table(image)) << "Retained page must contain a table";
    }
}

TEST_F(DetectTablesPdf, RejectsExistingOutput) {
    const fs::path output = "output/detect_tables_docs/fixture.pdf";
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

TEST_F(DetectTablesPdf, OmitsOutputWhenNoPagesContainTables) {
    const fs::path output = "output/detect_tables_docs/fixture.pdf";
    const std::string sentinel = "unrelated existing output\n";
    fs::create_directories(output.parent_path());
    {
        std::ofstream file(output, std::ios::binary);
        file << sentinel;
        file.close();
        ASSERT_TRUE(file.good());
    }
    cv::Mat blank(1000, 800, CV_8UC3, cv::Scalar(255, 255, 255));
    {
        Surface pdf(cairo_pdf_surface_create("empty.pdf", 192, 240), cairo_surface_destroy);
        Context context(cairo_create(pdf.get()), cairo_destroy);
        append_page(pdf.get(), context.get(), blank, 192, 240);
        cairo_surface_finish(pdf.get());
        check_cairo(cairo_surface_status(pdf.get()));
    }
    process_pdf("empty.pdf");
    ASSERT_FALSE(fs::exists("output/detect_tables_docs/empty.pdf"))
        << "No output must be created when all pages are removed";
    for (const auto& entry : fs::directory_iterator("output/detect_tables_docs")) {
        EXPECT_EQ(entry.path().filename(), "fixture.pdf") << "Temporary output must be removed";
    }
    std::ifstream file(output, std::ios::binary);
    ASSERT_TRUE(file.is_open());
    EXPECT_EQ(std::string(std::istreambuf_iterator<char>(file), {}), sentinel);
}

} // namespace
