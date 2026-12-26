#include <gtest/gtest.h>
#include "pdf/coordinates.h"
#include "pdf/render.h"
#include <limits>
#include "pdf/pdf_enhance_contrast.h"
using namespace parsing::contrast_pdf;

TEST(Contrast, HonorsThresholdBoundaries) {
    cv::Mat ramp(1, 256, CV_8UC3);
    for (int x = 0; x < 256; ++x) ramp.at<cv::Vec3b>(0, x) = cv::Vec3b(x, x, x);
    for (int threshold : {0, 100, 180, 255}) {
        SCOPED_TRACE(::testing::Message() << "threshold=" << threshold);
        const auto result = remove_low_contrast(ramp, threshold);
        for (int x = 0; x < 256; ++x) {
            EXPECT_TRUE((result.at<unsigned char>(0, x) == (x >= threshold ? 255 : 0)))
                << "Threshold boundary failed";
        }
    }
}

TEST(Contrast, ConvertsColorsToGrayscaleBeforeThresholding) {
    cv::Mat colors(1, 2, CV_8UC3);
    colors.at<cv::Vec3b>(0, 0) = cv::Vec3b(0, 0, 255);
    colors.at<cv::Vec3b>(0, 1) = cv::Vec3b(0, 255, 255);
    const auto binary = remove_low_contrast(colors, 180);
    EXPECT_TRUE((binary.at<unsigned char>(0, 0) == 0 && binary.at<unsigned char>(0, 1) == 255))
        << "Convert to grayscale before thresholding";
}

TEST(Contrast, RejectsInvalidThreshold) {
    const cv::Mat image(1, 256, CV_8UC3, cv::Scalar::all(255));
    EXPECT_THROW(remove_low_contrast(image, 256), std::exception);
}

TEST(Raster, ConvertsAtTheRequestedResolutionWithoutRounding) {
    using namespace parsing::pdf;
    EXPECT_EQ(default_dpi, 300);
    EXPECT_EQ(points_per_pixel(144), 0.5);
    EXPECT_EQ(pixels_per_point(216), 3.0);
    EXPECT_EQ(points_to_pixels(18.25, 144), 36.5);
    EXPECT_EQ(pixels_to_points(101, 144), 50.5);
    // Precomputing the ratio changes the last bit for these page dimensions.
    EXPECT_EQ(points_to_pixels(92, 300), 92.0 * 300 / 72);
    EXPECT_EQ(pixels_to_points(402, 300), 402.0 * 72 / 300);
}

TEST(Raster, ChecksPixelCountAndPaddedStrideWithoutRendering) {
    using parsing::pdf::check_render_dimensions;
    constexpr int max_side = (std::numeric_limits<int>::max() - 3) / 3;
    EXPECT_NO_THROW(check_render_dimensions(max_side, 1, 72));
    EXPECT_THROW(check_render_dimensions(1, max_side + 1, 72), std::overflow_error);
    EXPECT_NO_THROW(check_render_dimensions(46340, 46340, 72));
    EXPECT_THROW(check_render_dimensions(46340.1, 46340.1, 72), std::overflow_error);
    EXPECT_THROW(check_render_dimensions(1, 1, 0), std::invalid_argument);
    EXPECT_THROW(check_render_dimensions(std::numeric_limits<double>::quiet_NaN(), 1, 72),
                 std::invalid_argument);
}

TEST(Raster, RoundsEachScaledSideUpBeforeCheckingThePixelProduct) {
    using parsing::pdf::check_render_dimensions;
    // At 144 dpi this is 65535 x 32768. One extra column reaches 2^31 pixels.
    for (bool rotated : {false, true}) {
        SCOPED_TRACE(rotated);
        const auto check = [rotated](double side) {
            check_render_dimensions(rotated ? 16384 : side, rotated ? side : 16384, 144);
        };
        EXPECT_NO_THROW(check(32767.5));
        EXPECT_THROW(check(32767.501), std::overflow_error);
    }
    EXPECT_THROW(check_render_dimensions(1, std::numeric_limits<double>::max(), 300),
                 std::overflow_error);
    EXPECT_THROW(check_render_dimensions(1, 1, std::numeric_limits<double>::infinity()),
                 std::invalid_argument);
}

TEST(Raster, RejectsInvalidImageAndPageBeforeWriting) {
    cv::Mat pixel(1, 1, CV_8UC1);
    EXPECT_THROW(append_page(nullptr, nullptr, {}, 1, 1), std::invalid_argument);
    EXPECT_THROW(append_page(nullptr, nullptr, pixel, 0, 1), std::invalid_argument);
    EXPECT_THROW(append_page(nullptr, nullptr, pixel, 1, std::numeric_limits<double>::infinity()),
                 std::invalid_argument);
    pixel.cols = std::numeric_limits<int>::max();
    EXPECT_THROW(append_page(nullptr, nullptr, pixel, 1, 1), std::overflow_error);
}
