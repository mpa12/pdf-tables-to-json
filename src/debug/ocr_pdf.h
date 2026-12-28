#pragma once
#include "debug/page_trace.h"
#include "debug/stage_pdf.h"

namespace parsing::debug {
class OcrPdf {
  public:
    explicit OcrPdf(const std::filesystem::path& run);
    void skipped(cv::Size size, const std::string& status);
    void borders(const cv::Mat& aligned, const cv::Mat& erase, const std::string& status);
    void append(const cv::Mat& cleaned, const tables_to_json::Grid& grid, const CellTraces& cells,
                const std::string& status, const OrientationDetails& orientations);
    void publish(int expected_pages = -1);

  private:
    StagePdf removed_, cleaned_, source_, regions_, artifacts_, first_, confidence_, retries_;
};
} // namespace parsing::debug
