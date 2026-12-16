#include "pdf/pdf_highlight_lines.h"
namespace parsing::red_lines_pdf {
cv::Mat highlight_lines(const cv::Mat& image) {
    const auto detected = line_detection::detect(image, {minimum_fraction, true});
    cv::Mat result = image.clone();
    line_detection::draw(result, detected, cv::Scalar(0, 0, 255));
    return result;
}

} // namespace parsing::red_lines_pdf
