#include "pdf/pdf_deskew.h"
#include "support/working_directory.h"
#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <fstream>
#include <iterator>

using namespace parsing::rotate_pdf;

namespace {

class RotatePdf : public testing::Test {
  protected:
    test_support::WorkingDirectory working_directory;

    void SetUp() override {
        cv::Mat blank(1000, 800, CV_8UC3, cv::Scalar(255, 255, 255));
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
    }
};

TEST_F(RotatePdf, PreservesPagesAndTransformsContent) {
    process_pdf("fixture.pdf");
    std::unique_ptr<poppler::document> result(
        poppler::document::load_from_file("output/rotated_docs/fixture.pdf"));
    ASSERT_NE(result, nullptr);
    ASSERT_EQ(result->pages(), 3) << "Output must preserve page count";
    std::unique_ptr<poppler::page> first(result->create_page(0));
    std::unique_ptr<poppler::page> middle(result->create_page(1));
    ASSERT_NE(first, nullptr);
    ASSERT_NE(middle, nullptr);
    EXPECT_GT(first->page_rect().width(), middle->page_rect().width())
        << "Blank page must remain in its original position without rotation";
}

TEST_F(RotatePdf, RejectsExistingOutput) {
    const fs::path output = "output/rotated_docs/fixture.pdf";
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
