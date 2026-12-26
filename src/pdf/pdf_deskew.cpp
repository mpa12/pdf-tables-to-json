#include "pdf/pdf_deskew.h"
#include "pdf/raster_writer.h"
#include <iostream>

namespace parsing::rotate_pdf {

void process_pdf(const fs::path& input) {
    const fs::path output = fs::path("output/rotated_docs") / input.filename();
    pdf::transform_pdf(
        input, output, dpi,
        [](const cv::Mat& image, int number, int count, const pdf::AppendRaster& append) {
            const auto alignment = find_alignment(image);
            std::cout << "Page " << number << '/' << count << ": ";
            if (alignment) {
                std::cout << "rotation " << std::fixed << std::setprecision(4) << alignment->angle
                          << " degrees\n";
                if (std::abs(alignment->angle) > 0.001) {
                    append(rotate_image(image, alignment->angle));
                    return;
                }
            } else {
                std::cout << "no qualifying lines; no rotation\n";
            }
            append(image);
        });
}

} // namespace parsing::rotate_pdf
