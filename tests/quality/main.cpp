#include "compare.h"
#include "pipeline/pdf_extract_tables.h"
#include "io/cli_integer.h"
#include <chrono>
#include <fstream>
#include <sstream>

namespace {
using Json = nlohmann::json;
Json load(const char* path) {
    std::ifstream input(path);
    if (!input) throw std::runtime_error(std::string("Cannot open ") + path);
    return Json::parse(input);
}

Json measure(const char* path, size_t workers) {
    using namespace parsing::process_pdf;
    using Clock = std::chrono::steady_clock;
    cv::setNumThreads(1);
    std::vector<PageMetrics> pages;
    const auto start = Clock::now();
    const auto result = measure_pdf(path, workers, pages);
    const std::chrono::duration<double, std::milli> elapsed = Clock::now() - start;
    Json details = Json::array();
    PageMetrics total;
    for (size_t i = 0; i < pages.size(); ++i) {
        const auto& p = pages[i];
        total.ocr_calls += p.ocr_calls;
        total.native_cells += p.native_cells;
        total.skipped_empty += p.skipped_empty;
        total.ocr_retries += p.ocr_retries;
        total.retried_cells += p.retried_cells;
        details.push_back({{"sourcePage", i + 1},
                           {"kept", result[i].kept},
                           {"ms", p.milliseconds},
                           {"ocrCalls", p.ocr_calls},
                           {"nativeCells", p.native_cells},
                           {"skippedEmpty", p.skipped_empty},
                           {"retriedCells", p.retried_cells},
                           {"ocrRetries", p.ocr_retries}});
    }
    std::ostringstream out;
    write_result(out, result);
    return {{"workers", workers},
            {"totalMs", elapsed.count()},
            {"pages", std::move(details)},
            {"ocrCalls", total.ocr_calls},
            {"nativeCells", total.native_cells},
            {"skippedEmpty", total.skipped_empty},
            {"retriedCells", total.retried_cells},
            {"ocrRetries", total.ocr_retries},
            {"result", Json::parse(out.str())}};
}
} // namespace

int main(int argc, char** argv) {
    try {
        const std::string mode = argc > 1 ? argv[1] : "";
        Json report;
        if (mode == "measure" && (argc == 3 || argc == 4)) {
            report = measure(argv[2], argc == 4 ? parsing::cli::parse_unsigned_decimal<size_t>(
                                                      argv[3], "Invalid workers")
                                                : 2);
        } else if ((mode == "baseline" || mode == "ground-truth") && argc == 4) {
            report = quality::compare(load(argv[2]), load(argv[3]));
            report["referenceKind"] = mode;
        } else {
            std::cerr << "Usage: table_quality measure input.pdf [workers]\n"
                         "       table_quality baseline|ground-truth reference.json actual.json\n";
            return 2;
        }
        std::cout << report.dump(2) << std::endl;
        return std::cout ? 0 : 1;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
