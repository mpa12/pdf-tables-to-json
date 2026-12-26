#include "pdf/pdf_enhance_contrast.h"
#include "pdf/raster_writer.h"
#include <iostream>

namespace parsing::contrast_pdf {

void process_pdf(const fs::path& input, int threshold) {
    if (threshold < 0 || threshold > 255) {
        throw std::runtime_error("Threshold must be an integer from 0 to 255.");
    }
    const fs::path output = fs::path("output/contrast_docs") / input.filename();
    pdf::transform_pdf(
        input, output, dpi,
        [threshold](const cv::Mat& image, int number, int count, const pdf::AppendRaster& append) {
            append(remove_low_contrast(image, threshold));
            std::cout << "Page " << number << '/' << count << ": grayscale, threshold " << threshold
                      << '\n';
        });
}

} // namespace parsing::contrast_pdf
