#include "pdf/pdf_denoise.h"
#include "pdf/raster_writer.h"
#include <iostream>

namespace parsing::denoise_pdf {

void process_pdf(const fs::path& input, int max_area, int threshold) {
    validate_options(max_area, threshold);
    const fs::path output = fs::path("output/denoise_docs") / input.filename();
    pdf::transform_pdf(input, output, dpi,
                       [max_area, threshold](const cv::Mat& image, int number, int count,
                                             const pdf::AppendRaster& append) {
                           append(remove_noise(image, max_area, threshold));
                           std::cout << "Page " << number << '/' << count
                                     << ": removed specks up to " << max_area << " pixels\n";
                       });
}

} // namespace parsing::denoise_pdf
