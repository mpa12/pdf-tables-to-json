#pragma once
#include "pipeline/pdf_extract_tables.h"
#include <poppler/cpp/poppler-document.h>
#include <opencv2/core.hpp>
#include <memory>
#include <mutex>
#include <vector>

namespace parsing::text_layer_pdf {
class WorkerOcr;
}

namespace parsing::process_pdf::detail {
// Workers share this reader, never a Poppler page or a borrowed pixel view.
class DocumentReader {
  public:
    explicit DocumentReader(const fs::path& input);
    [[nodiscard]] int page_count();
    [[nodiscard]] cv::Mat grayscale(int index);
    [[nodiscard]] std::vector<tables_to_json::Word> words(int index);

  private:
    std::unique_ptr<poppler::document> document_;
    std::mutex mutex_;
};

// Only reuse native words supported by this cell's ink. The page and clipped
// region use aligned pixels at default DPI; the word boxes use PDF points.
[[nodiscard]] bool native_text_covers_ink(const tables_to_json::GridCell& cell,
                                          const cv::Rect& region, const cv::Mat& gray);

[[nodiscard]] PageResult process_page(DocumentReader& reader, int index,
                                      text_layer_pdf::WorkerOcr& ocr, PageMetrics* metrics);
} // namespace parsing::process_pdf::detail
