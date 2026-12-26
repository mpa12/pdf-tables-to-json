#include "report.h"
#include <sstream>
#include <stdexcept>
#include <utility>

namespace quality {
namespace {
using Json = nlohmann::json;
using parsing::process_pdf::PageMetrics;
using parsing::process_pdf::PageResult;
using parsing::tables_to_json::Confidence;

const char* label(Confidence confidence) {
    switch (confidence) {
    case Confidence::unlikely:
        return "unlikely";
    case Confidence::ambiguous:
        return "ambiguous";
    case Confidence::strong:
        return "strong";
    }
    throw std::logic_error("Unknown structure confidence");
}

Json components(const PageMetrics& page) {
    auto items = Json::array();
    for (const auto& c : page.components) {
        items.push_back({{"confidence", label(c.confidence)},
                         {"cells", c.cells},
                         {"sharedBorders", c.shared},
                         {"support", c.support},
                         {"openFraction", c.open_fraction}});
    }
    return items;
}

// Only additive counters belong here. In particular, page times can overlap.
Json counts(const PageResult& result, const PageMetrics& page) {
    size_t exported_cells = 0;
    for (const auto& table : result.tables)
        for (const auto& row : table) exported_cells += row.size();
    return {{"detectedCells", page.detected_cells},
            {"exportedTables", result.tables.size()},
            {"exportedCells", exported_cells},
            {"omittedNativeWords", result.stats.omitted_words},
            {"ocrCalls", page.ocr_calls},
            {"nativeCells", page.native_cells},
            {"skippedEmpty", page.skipped_empty},
            {"retriedCells", page.retried_cells},
            {"ocrRetries", page.ocr_retries},
            {"recoveredPaleCells", page.recovered_pale_cells},
            {"recognizedPaleCells", page.recognized_pale_cells},
            {"changedRetryCells", page.changed_retry_cells}};
}
} // namespace

Json make_report(const parsing::process_pdf::ProcessingResult& result,
                 const std::vector<PageMetrics>& pages, size_t workers, double total_ms) {
    if (pages.size() != result.size()) throw std::logic_error("Mismatched source page counts");
    auto report = counts({}, {});
    auto details = Json::array();
    size_t retained = 0;
    for (size_t i = 0; i < pages.size(); ++i) {
        const auto& page = pages[i];
        auto detail = counts(result[i], page);
        for (const auto& [key, count] : detail.items())
            report[key] = report.at(key).get<size_t>() + count.get<size_t>();
        const bool kept = result[i].kept;
        detail["sourcePage"] = i + 1;
        detail["kept"] = kept;
        detail["retainedPage"] = kept ? Json(++retained) : Json(nullptr);
        detail["gridMethod"] = kept ? Json(page.adaptive ? "adaptive" : "fixed") : Json(nullptr);
        detail["components"] = components(page);
        detail["ms"] = page.milliseconds;
        details.push_back(std::move(detail));
    }
    std::ostringstream out;
    write_result(out, result);
    report["workers"] = workers;
    report["totalMs"] = total_ms;
    report["retainedPages"] = retained;
    report["pages"] = std::move(details);
    report["result"] = Json::parse(out.str());
    return report;
}
} // namespace quality
