#include "pdf/pdf_highlight_lines.h"
#include "pdf/raster_writer.h"
#include <iostream>

namespace parsing::red_lines_pdf {

void process_pdf(const fs::path& input) {
    const fs::path output = fs::path("output/red_lines") / input.filename();
    pdf::transform_pdf(
        input, output, dpi,
        [](const cv::Mat& image, int number, int count, const pdf::AppendRaster& append) {
            append(highlight_lines(image));
            std::cout << "Page " << number << '/' << count << ": lines highlighted in red\n";
        });
}

} // namespace parsing::red_lines_pdf
