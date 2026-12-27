#include "image/scan_correction.h"
#include "pdf/pdf_enhance_contrast.h"
#include <gtest/gtest.h>
#include <opencv2/imgproc.hpp>
#include <algorithm>
#include <cmath>

namespace {
using namespace parsing::scan_artifacts;

// A narrow graded shadow, with the darker shade prevailing at intersections.
void shade(cv::Mat page, const cv::Mat& clean, cv::Rect bounds, Orientation direction) {
    for (int y = bounds.y; y < bounds.br().y; ++y) {
        for (int x = bounds.x; x < bounds.br().x; ++x) {
            const int offset = direction == Orientation::vertical ? x - bounds.x : y - bounds.y;
            const int drop = 25 + 25 * std::min(offset, 6 - offset);
            auto& pixel = page.at<uchar>(y, x);
            pixel = std::min(
                pixel, cv::saturate_cast<uchar>(clean.at<uchar>(y, x) * (245 - drop) / 245.0));
        }
    }
}

TEST(ScanCorrection, OpensFalseStrokeOnThreeWithoutOpeningEightOrLosingMarks) {
    cv::Mat clean(720, 600, CV_8U, cv::Scalar(245));
    // Identical open lobes except for the real left stroke on the second digit.
    for (int top : {150, 300}) {
        for (int y : {top, top + 20, top + 40}) cv::line(clean, {100, y}, {120, y}, 30, 2);
        cv::line(clean, {120, top}, {120, top + 40}, 30, 2);
    }
    cv::line(clean, {100, 300}, {100, 340}, 30, 2);
    cv::putText(clean, "-10.1", {65, 465}, cv::FONT_HERSHEY_SIMPLEX, 2, 55, 2);
    cv::putText(clean, "10", {225, 464}, cv::FONT_HERSHEY_SIMPLEX, 1, 202, 1);
    cv::line(clean, {15, 520}, {550, 520}, 15, 1);
    cv::Mat backing(750, 650, CV_8U, cv::Scalar(20));
    auto page = backing(cv::Rect(25, 16, clean.cols, clean.rows));
    clean.copyTo(page);
    for (int x : {97, 192, 230}) shade(page, clean, {x, 0, 7, page.rows}, Orientation::vertical);
    shade(page, clean, {0, 427, page.cols, 7}, Orientation::horizontal);
    shade(page, clean, {0, 462, page.cols, 7}, Orientation::horizontal);
    const auto original = backing.clone();
    const auto bands = detect(page, 300);
    ASSERT_EQ(bands.size(), 5u);
    const Correction correction(page, bands, 300);
    const cv::Rect region(65, 125, 225, 420);
    auto crop = correction.apply(page, region);
    ASSERT_EQ(crop.size(), region.size());
    constexpr int threshold = parsing::contrast_pdf::default_threshold;
    const cv::Rect open(100, 154, 1, 13), closed(100, 304, 1, 13);
    ASSERT_EQ(cv::countNonZero(page(open) < threshold), open.height);
    EXPECT_EQ(cv::countNonZero(crop(open - region.tl()) < threshold), 0);
    EXPECT_EQ(cv::countNonZero(crop(closed - region.tl()) < threshold), closed.height);
    EXPECT_LE(cv::norm(crop, clean(region), cv::NORM_INF), 1);
    EXPECT_EQ(cv::countNonZero((crop < threshold) != (clean(region) < threshold)), 0);
    crop.setTo(0);
    EXPECT_EQ(cv::countNonZero(backing != original), 0);
}

TEST(ScanCorrection, ClipsAtImageEdgesAndSkipsUnsupportedGapAndDuplicateGains) {
    cv::Mat clean(660, 540, CV_8U, cv::Scalar(245));
    cv::line(clean, {0, 505}, {90, 505}, 95);
    auto page = clean.clone();
    const cv::Rect upper(0, 0, 7, 250), lower(0, 370, 7, 290);
    for (auto span : {upper, lower}) shade(page, clean, span, Orientation::vertical);
    page(cv::Rect(0, 250, 7, 120)).setTo(165);
    page.col(8).setTo(40);
    const Band band{Orientation::vertical, upper | lower, 245, 100, {upper, lower}};
    const Correction correction(page, {band, band}, 300);
    const cv::Rect request(-10, -5, 65, 700);
    const auto result = correction.apply(page, request);
    ASSERT_EQ(result.size(), cv::Size(55, 660));
    EXPECT_LE(cv::norm(result(upper), clean(upper), cv::NORM_INF), 1);
    EXPECT_LE(cv::norm(result(lower), clean(lower), cv::NORM_INF), 1);
    const cv::Rect region({}, result.size());
    EXPECT_EQ(cv::countNonZero((result != page(region)) & (mask({band}, region) == 0)), 0);
    EXPECT_TRUE(correction.apply(page, {600, 0, 20, 20}).empty());
}

TEST(ScanCorrection, AdaptsToLocalPaperLimitsGainAndLeavesInkOnlyTracksAlone) {
    cv::Mat source(600, 260, CV_8U, cv::Scalar(255));
    const cv::Rect span(80, 0, 7, source.rows);
    source.rowRange(300, 600).setTo(210);
    source(span).setTo(125);
    source.col(81).setTo(40); // No paper sample under a solid printed line.
    source.at<uchar>(98, 84) = 80;
    const Band band{Orientation::vertical, span, 255, 105, {span}};
    const Correction correction(source, {band}, 300);
    auto page = source.clone();
    source.release();
    page.row(310).setTo(255); // Border erased after estimating paper.
    const auto crop = correction.apply(page, span);
    EXPECT_EQ(cv::countNonZero(crop.col(1) != page.col(81)), 0);
    EXPECT_EQ(crop.at<uchar>(98, 4), 144);
    EXPECT_EQ(crop.at<uchar>(99, 4), 225);
    EXPECT_EQ(crop.at<uchar>(310, 4), 255);
    EXPECT_EQ(crop.at<uchar>(450, 4), 210);
}

TEST(ScanCorrection, MissingDarkAndWeakEvidenceLeaveAnIndependentCopy) {
    cv::Mat page(320, 190, CV_8U, cv::Scalar(245));
    const cv::Rect span(62, 0, 7, page.rows);
    const Band valid{Orientation::vertical, span, 245, 80, {span}};
    for (int shade : {0, 60, 238, 245}) {
        page(span).setTo(shade);
        const auto result = Correction(page, {valid}, 300).apply(page, span);
        EXPECT_EQ(cv::countNonZero(result != page(span)), 0);
    }
    page(span).setTo(165);
    auto invalid = valid;
    invalid.background = 300;
    auto weak = valid;
    weak.strength = 5;
    for (const auto& bands : std::vector<std::vector<Band>>{{}, {invalid}, {weak}}) {
        auto result = Correction(page, bands, 300).apply(page, span);
        EXPECT_EQ(cv::countNonZero(result != page(span)), 0);
        result.setTo(0);
        EXPECT_EQ(cv::countNonZero(page(span) != 165), 0);
    }
    page.setTo(60);
    page(span).setTo(135);
    EXPECT_EQ(cv::countNonZero(Correction(page, {valid}, 300).apply(page, span) != 135), 0);
    EXPECT_TRUE(Correction({}, {}, 300).apply({}, span).empty());
}

TEST(ScanCorrection, MapsOnlySupportThroughWinningCanvasWithoutRotatingOrRestoringBorders) {
    cv::Mat source(720, 560, CV_8U, cv::Scalar(245));
    source.colRange(55, 64).setTo(160);
    source.rowRange(132, 138).setTo(160);
    const auto bands = detect(source, 300);
    ASSERT_EQ(bands.size(), 2u);
    const Correction correction(source, bands, 300);
    const auto support = mask(bands, cv::Rect({}, source.size()));
    for (double angle : {0., -4.7, 2.3}) {
        SCOPED_TRACE(angle);
        const auto transform = parsing::rotate_pdf::rotation(source.size(), angle);
        // Independent double-precision reference about the two canvas centers.
        // warpAffine rounds its fixed-point sampling coordinates near half pixels.
        const double radians = angle * CV_PI / 180;
        const double sine = std::sin(radians), cosine = std::cos(radians);
        cv::Mat mapped(transform.size, CV_8U, cv::Scalar(0));
        for (int y = 0; y < mapped.rows; ++y) {
            for (int x = 0; x < mapped.cols; ++x) {
                const double dx = x - (mapped.cols - 1) / 2.0;
                const double dy = y - (mapped.rows - 1) / 2.0;
                const cv::Point p(cvRound(dx * cosine - dy * sine + (source.cols - 1) / 2.0),
                                  cvRound(dx * sine + dy * cosine + (source.rows - 1) / 2.0));
                if (cv::Rect({}, source.size()).contains(p))
                    mapped.at<uchar>(y, x) = support.at<uchar>(p);
            }
        }
        auto aligned = transform.apply(source);
        aligned.rowRange(145, 153).setTo(255);
        const auto original = aligned.clone();
        const cv::Rect request(11, -9, 230, 650);
        const auto region = request & cv::Rect({}, aligned.size());
        const auto result = correction.apply(aligned, request, transform);
        ASSERT_EQ(result.size(), region.size());
        const cv::Mat changed = result != original(region);
        EXPECT_EQ(cv::countNonZero(changed != (mapped(region) & (original(region) != 255))), 0);
        EXPECT_EQ(cv::countNonZero(result.rowRange(145, 153) != 255), 0);
        EXPECT_EQ(cv::countNonZero(aligned != original), 0);
        cv::Mat core;
        cv::erode(mapped(region), core, cv::Mat::ones(5, 5, CV_8U));
        ASSERT_GT(cv::countNonZero(core), 1000);
        EXPECT_EQ(cv::countNonZero((result < 240) & core), 0);
    }
}
} // namespace
