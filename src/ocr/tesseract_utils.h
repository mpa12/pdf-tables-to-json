#pragma once
#include <opencv2/core.hpp>
#include <tesseract/baseapi.h>
#include <leptonica/allheaders.h>
#include <memory>

namespace parsing::text_layer_pdf {
struct PixDeleter {
    void operator()(PIX* image) const { pixDestroy(&image); }
};
using PixPtr = std::unique_ptr<PIX, PixDeleter>;
[[nodiscard]] PixPtr make_pix(const cv::Mat& rgb);

// Clear only the current page; keep the engine initialized for the next one.
struct OcrStateGuard {
    explicit OcrStateGuard(tesseract::TessBaseAPI& engine)
        : api(engine), mode(api.GetPageSegMode()) {}
    OcrStateGuard(const OcrStateGuard&) = delete;
    OcrStateGuard& operator=(const OcrStateGuard&) = delete;
    tesseract::TessBaseAPI& api;
    const tesseract::PageSegMode mode;
    ~OcrStateGuard() {
        api.Clear();
        api.SetPageSegMode(mode);
    }
};
} // namespace parsing::text_layer_pdf
