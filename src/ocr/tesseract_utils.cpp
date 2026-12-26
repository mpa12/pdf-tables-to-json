#include "ocr/tesseract_utils.h"
#include "pdf/coordinates.h"
#include <stdexcept>

namespace parsing::text_layer_pdf {
PixPtr make_pix(const cv::Mat& rgb) {
    PixPtr image(pixCreate(rgb.cols, rgb.rows, 32));
    if (!image) throw std::runtime_error("Cannot allocate OCR image.");
    pixSetResolution(image.get(), pdf::default_dpi, pdf::default_dpi);
    auto* data = pixGetData(image.get());
    const int stride = pixGetWpl(image.get());
    for (int y = 0; y < rgb.rows; ++y) {
        if (rgb.type() == CV_8UC1) {
            // Preserve the same 32-bit RGB samples without a three-channel page copy.
            const auto* row = rgb.ptr<uchar>(y);
            for (int x = 0; x < rgb.cols; ++x)
                composeRGBPixel(row[x], row[x], row[x], &data[size_t(y) * stride + x]);
            continue;
        }
        const auto* row = rgb.ptr<cv::Vec3b>(y);
        for (int x = 0; x < rgb.cols; ++x)
            composeRGBPixel(row[x][0], row[x][1], row[x][2], &data[size_t(y) * stride + x]);
    }
    return image;
}
} // namespace parsing::text_layer_pdf
