#include <gtest/gtest.h>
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
