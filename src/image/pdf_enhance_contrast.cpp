#include "pdf/pdf_enhance_contrast.h"
namespace parsing::contrast_pdf {
cv::Mat remove_low_contrast(const cv::Mat& image, int threshold) {
    if (threshold < 0 || threshold > 255) {
        throw std::runtime_error("Threshold must be an integer from 0 to 255.");
    }
    cv::Mat gray;
    cv::cvtColor(image, gray, cv::COLOR_BGR2GRAY);
    cv::Mat binary;
    // Values below the threshold become black; all others become white.
    cv::compare(gray, threshold, binary, cv::CMP_GE);
    return binary;
}

} // namespace parsing::contrast_pdf
