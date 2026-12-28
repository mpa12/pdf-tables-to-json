#include <gtest/gtest.h>
#include "pdf/pdf_denoise.h"
using namespace parsing::denoise_pdf;

TEST(Denoise, RemovesSmallComponentsWithoutChangingSource) {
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
    EXPECT_EQ(cv::norm(result, expected, cv::NORM_INF), 0)
        << "Remove only small components; preserve colors, diagonals and threshold boundary";
    EXPECT_TRUE((image.at<cv::Vec3b>(0, 0) != white)) << "Input must not change";
}

TEST(Denoise, AcceptsConfigurableArea) {
    const cv::Vec3b white(255, 255, 255);
    cv::Mat image(100, 100, CV_8UC3, cv::Scalar(255, 255, 255));
    image.at<cv::Vec3b>(0, 0) = cv::Vec3b(0, 0, 0);
    cv::rectangle(image, {10, 10, 2, 2}, cv::Scalar(80, 80, 80), cv::FILLED);
    cv::rectangle(image, {20, 20, 1, 5}, cv::Scalar(0, 0, 0), cv::FILLED);
    cv::rectangle(image, {40, 40, 20, 30}, cv::Scalar(20, 80, 150), cv::FILLED);
    for (int i = 0; i < 5; ++i) image.at<cv::Vec3b>(70 + i, 70 + i) = cv::Vec3b(0, 0, 0);
    image.at<cv::Vec3b>(90, 90) = cv::Vec3b(245, 245, 245);
    EXPECT_TRUE((remove_noise(image, 5).at<cv::Vec3b>(20, 20) == white))
        << "Area must be configurable";
}

TEST(Denoise, CleansSpecksOnlyInSmallEnclosures) {
    cv::Mat enclosed(240, 240, CV_8UC3, cv::Scalar(255, 255, 255));
    cv::rectangle(enclosed, {10, 10, 45, 50}, cv::Scalar(0, 0, 0), 3);
    cv::rectangle(enclosed, {25, 25, 4, 4}, cv::Scalar(0, 0, 0), cv::FILLED);
    cv::rectangle(enclosed, {10, 80, 200, 150}, cv::Scalar(0, 0, 0), 3);
    cv::rectangle(enclosed, {25, 100, 4, 4}, cv::Scalar(0, 0, 0), cv::FILLED);
    auto enclosed_expected = enclosed.clone();
    cv::rectangle(enclosed_expected, {25, 25, 4, 4}, cv::Scalar(255, 255, 255), cv::FILLED);
    EXPECT_EQ(cv::norm(remove_noise(enclosed), enclosed_expected, cv::NORM_INF), 0)
        << "Clean enclosed specks without changing outlines or dots in large table cells";
}

TEST(Denoise, LeavesBlankPagesUnchanged) {
    cv::Mat blank(10, 10, CV_8UC3, cv::Scalar(255, 255, 255));
    EXPECT_EQ(cv::norm(remove_noise(blank), blank, cv::NORM_INF), 0) << "Blank page changed";
}

TEST(Denoise, RejectsInvalidOptions) {
    const cv::Mat image(100, 100, CV_8UC3, cv::Scalar::all(255));
    for (const auto& options :
         std::vector<std::pair<int, int>>{{0, 245}, {1001, 245}, {4, 0}, {4, 256}}) {
        SCOPED_TRACE(::testing::Message()
                     << "area=" << options.first << ", threshold=" << options.second);
        EXPECT_THROW(remove_noise(image, options.first, options.second), std::exception);
    }
}

TEST(Denoise, InPlaceGrayMatchesColorOnStridedInput) {
    cv::Mat storage(90, 150, CV_8U, cv::Scalar(127));
    auto page = storage(cv::Rect(5, 6, 117, 70));
    page.setTo(255);
    cv::rectangle(page, {12, 12, 40, 35}, 0, 3);
    cv::rectangle(page, {21, 21, 4, 4}, 0, cv::FILLED);
    page.at<uchar>(1, 1) = 0;
    cv::Mat color, expected;
    cv::cvtColor(page, color, cv::COLOR_GRAY2BGR);
    cv::cvtColor(remove_noise(color), expected, cv::COLOR_BGR2GRAY);
    remove_noise_in_place(page);
    EXPECT_EQ(cv::norm(page, expected, cv::NORM_INF), 0);
    EXPECT_EQ(storage.at<uchar>(7, 6), 255);
    EXPECT_EQ(storage.at<uchar>(7, 4), 127);
}
