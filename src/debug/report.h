#pragma once
#include "debug/page_trace.h"
#include "debug/metrics.h"
#include "image/scan_artifacts.h"
#include "io/files.h"
#include "pipeline/pdf_extract_tables.h"
#include <chrono>
#include <fstream>

namespace parsing::debug {
struct PageInfo {
    cv::Size size;
    bool kept, adaptive, adaptive_evaluated, reconstructed;
    double rotation;
    tables_to_json::GroupConfidence confidence;
    std::vector<scan_artifacts::Band> artifacts{};
    OrientationDetails orientations{};
};

// Own both temporary streams from preflight onward. Only the single tracing
// worker appends pages; the caller finalizes after the worker has joined.
class Report {
  public:
    explicit Report(const std::filesystem::path& run);
    void capture(const PageInfo& page, const tables_to_json::Grid& grid, const CellTraces& cells,
                 const tables_to_json::ExportMap& mapping,
                 const std::vector<tables_to_json::Table>& tables);
    void append(const process_pdf::PageResult& result, const process_pdf::PageMetrics& metrics);
    void publish(const std::filesystem::path& input, const process_pdf::ProcessingResult& result);

  private:
    struct JsonFile {
        explicit JsonFile(const std::filesystem::path& output);
        void publish();
        std::filesystem::path output;
        io::Temporary temporary;
        std::ofstream stream;
    };
    std::chrono::steady_clock::time_point start_ = std::chrono::steady_clock::now();
    JsonFile report_, result_;
    MetricTotals metrics_;
    nlohmann::json pending_;
    size_t pages_ = 0, retained_ = 0, tables_ = 0;
};
} // namespace parsing::debug
