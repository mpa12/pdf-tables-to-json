#include "pdf/denoise_pdf.h"
namespace parsing::denoise_pdf {
void validate_options(int max_area, int threshold) {
    if (max_area < 1 || max_area > 1000) {
        throw std::runtime_error("Maximum speck area must be an integer from 1 to 1000.");
    }
    if (threshold < 1 || threshold > 255) {
        throw std::runtime_error("Threshold must be an integer from 1 to 255.");
    }
}

cv::Mat remove_noise(const cv::Mat& image, int max_area,
                     int threshold) {
    validate_options(max_area, threshold);
    cv::Mat gray, foreground, labels, stats, centroids;
    cv::cvtColor(image, gray, cv::COLOR_BGR2GRAY);
    // Include pale edges in each component so removed specks leave no dark halo.
    cv::compare(gray, threshold, foreground, cv::CMP_LT);
    const int count = cv::connectedComponentsWithStats(foreground, labels, stats, centroids,
                                                       8, CV_32S);
    std::vector<unsigned char> remove(count, 0);
    for (int label = 1; label < count; ++label) {
        remove[label] = stats.at<int>(label, cv::CC_STAT_AREA) <= max_area;
    }
    // Only strengthen cleanup inside small enclosed holes, never whole table cells.
    std::vector<std::vector<cv::Point>> contours;
    std::vector<cv::Vec4i> hierarchy;
    cv::findContours(foreground, contours, hierarchy, cv::RETR_TREE, cv::CHAIN_APPROX_SIMPLE);
    for (size_t i = 0; i < contours.size(); ++i) {
        const int parent = hierarchy[i][3];
        if (parent < 0) continue;
        int depth = 0;
        for (int ancestor = parent; ancestor >= 0; ancestor = hierarchy[ancestor][3]) ++depth;
        if (depth % 2 != 0) continue;
        const auto hole = cv::boundingRect(contours[parent]);
        const double hole_area = cv::contourArea(contours[parent]);
        if (hole.width > 80 || hole.height > 80) continue;
        const auto point = contours[i].front();
        const int label = labels.at<int>(point);
        if (label > 0 && stats.at<int>(label, cv::CC_STAT_AREA) <= 64 &&
            stats.at<int>(label, cv::CC_STAT_AREA) <= hole_area * 0.15) {
            remove[label] = 1;
        }
    }
    cv::Mat result = image.clone();
    for (int y = 0; y < image.rows; ++y) {
        const auto* row_labels = labels.ptr<int>(y);
        auto* row = result.ptr<cv::Vec3b>(y);
        for (int x = 0; x < image.cols; ++x) {
            if (remove[row_labels[x]]) row[x] = cv::Vec3b(255, 255, 255);
        }
    }
    return result;
}




}
