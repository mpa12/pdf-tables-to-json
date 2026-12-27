#include "report.h"
#include "debug/metrics.h"
#include <sstream>
#include <stdexcept>
#include <utility>

namespace quality {
namespace {
using Json = nlohmann::json;
using parsing::process_pdf::PageMetrics;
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

} // namespace

Json make_report(const parsing::process_pdf::ProcessingResult& result,
                 const std::vector<PageMetrics>& pages, size_t workers, double total_ms) {
    if (pages.size() != result.size()) throw std::logic_error("Mismatched source page counts");
    parsing::debug::MetricTotals totals;
    auto details = Json::array();
    for (size_t i = 0; i < pages.size(); ++i) {
        const auto& page = pages[i];
        auto detail = totals.add(result[i], page);
        if (!result[i].kept) detail["gridMethod"] = nullptr;
        detail["components"] = components(page);
        detail["ms"] = page.milliseconds;
        const auto& times = page.stage_ms;
        detail["stageMs"] = {{"render", times.render},   {"grid", times.grid},
                             {"words", times.words},     {"coverage", times.coverage},
                             {"reading", times.reading}, {"export", times.export_cells}};
        details.push_back(std::move(detail));
    }
    auto report = totals.summary();
    std::ostringstream out;
    write_result(out, result);
    report["workers"] = workers;
    report["totalMs"] = total_ms;
    report["pages"] = std::move(details);
    report["result"] = Json::parse(out.str());
    return report;
}
} // namespace quality
