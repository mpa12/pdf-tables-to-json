#include "pdf/contrast_pdf.h"
using namespace parsing::contrast_pdf;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

int main() {
    try {
        cv::Mat ramp(1, 256, CV_8UC3);
        for (int x = 0; x < 256; ++x) ramp.at<cv::Vec3b>(0, x) = cv::Vec3b(x, x, x);
        for (int threshold : {0, 100, 180, 255}) {
            const auto result = remove_low_contrast(ramp, threshold);
            for (int x = 0; x < 256; ++x) {
                require(result.at<unsigned char>(0, x) == (x >= threshold ? 255 : 0),
                        "Threshold boundary failed");
            }
        }
        cv::Mat colors(1, 2, CV_8UC3);
        colors.at<cv::Vec3b>(0, 0) = cv::Vec3b(0, 0, 255);
        colors.at<cv::Vec3b>(0, 1) = cv::Vec3b(0, 255, 255);
        const auto binary = remove_low_contrast(colors, 180);
        require(binary.at<unsigned char>(0, 0) == 0 && binary.at<unsigned char>(0, 1) == 255,
                "Convert to grayscale before thresholding");
        bool refused = false;
        try {
            remove_low_contrast(ramp, 256);
        } catch (const std::exception&) {
            refused = true;
        }
        require(refused, "Invalid threshold must be rejected");
        std::cout << "All tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Test failed: " << error.what() << '\n';
        return 1;
    }
}
