#include "pdf/red_lines_pdf.h"
using namespace parsing::red_lines_pdf;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

int main() {
    try {
        cv::Mat image(1000, 800, CV_8UC3, cv::Scalar(255, 255, 255));
        cv::line(image, {100, 100}, {700, 100}, cv::Scalar(0, 0, 0), 3);
        cv::line(image, {100, 200}, {100, 800}, cv::Scalar(0, 0, 0), 3);
        cv::line(image, {200, 300}, {700, 400}, cv::Scalar(0, 0, 0), 5);
        cv::line(image, {400, 600}, {450, 600}, cv::Scalar(0, 0, 0), 3);
        const auto highlighted = highlight_lines(image);
        const cv::Vec3b red(0, 0, 255), black(0, 0, 0), white(255, 255, 255);
        require(highlighted.at<cv::Vec3b>(100, 400) == red, "Horizontal line must be red");
        require(highlighted.at<cv::Vec3b>(500, 100) == red, "Vertical line must be red");
        require(highlighted.at<cv::Vec3b>(350, 450) == red, "Inclined line must be red");
        require(highlighted.at<cv::Vec3b>(600, 425) == black, "Short line must stay unchanged");
        require(highlighted.at<cv::Vec3b>(900, 700) == white, "Background must stay unchanged");
        require(image.at<cv::Vec3b>(100, 400) == black, "Source image must not change");
        cv::Mat blank(1000, 800, CV_8UC3, cv::Scalar(255, 255, 255));
        require(cv::norm(blank, highlight_lines(blank), cv::NORM_INF) == 0,
                "Page without lines must stay unchanged");
        std::cout << "All tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Test failed: " << error.what() << '\n';
        return 1;
    }
}
