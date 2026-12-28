#include "compare.h"
#include "office_fixture.h"
#include "orientation_fixture.h"
#include "report.h"
#include "io/cli_integer.h"
#include <chrono>
#include <fstream>
#include <iostream>

namespace {
using Json = nlohmann::json;
Json load(const char* path) {
    std::ifstream input(path);
    if (!input) throw std::runtime_error(std::string("Cannot open ") + path);
    return Json::parse(input);
}

Json measure(const char* path, size_t workers, const Json* labels) {
    using namespace parsing::process_pdf;
    using Clock = std::chrono::steady_clock;
    cv::setNumThreads(1);
    std::vector<PageMetrics> pages;
    const auto start = Clock::now();
    const auto result = measure_pdf(path, workers, pages);
    const std::chrono::duration<double, std::milli> elapsed = Clock::now() - start;
    return quality::make_report(result, pages, workers, elapsed.count(), labels);
}
} // namespace

int main(int argc, char** argv) {
    try {
        const std::string mode = argc > 1 ? argv[1] : "";
        if (mode == "office-fixture" && argc == 3) {
            quality::write_office_fixture(argv[2]);
            return 0;
        }
        if (mode == "orientation-fixture" && argc == 3) {
            quality::write_orientation_fixture(argv[2]);
            return 0;
        }
        Json report;
        if (mode == "measure" && argc >= 3 && argc <= 5) {
            const auto workers =
                argc >= 4 ? parsing::cli::parse_unsigned_decimal<size_t>(argv[3], "Invalid workers")
                          : 2;
            const Json labels = argc == 5 ? load(argv[4]) : Json(nullptr);
            report = measure(argv[2], workers, argc == 5 ? &labels : nullptr);
        } else if ((mode == "baseline" || mode == "ground-truth") && argc == 4) {
            report = quality::compare(load(argv[2]), load(argv[3]));
            report["referenceKind"] = mode;
        } else {
            std::cerr
                << "Usage: table_quality office-fixture new-directory\n"
                   "       table_quality orientation-fixture new-directory\n"
                   "       table_quality measure input.pdf [workers [orientation-labels.json]]\n"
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
