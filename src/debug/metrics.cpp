#include "debug/metrics.h"
#include <stdexcept>

namespace parsing::debug {
using process_pdf::Coverage;
using Json = nlohmann::json;

const char* coverage_name(Coverage state) {
    switch (state) {
    case Coverage::reliable_native:
        return "reliableNative";
    case Coverage::confirmed_empty:
        return "confirmedEmpty";
    case Coverage::missing_text:
        return "missingText";
    case Coverage::incomplete:
        return "incomplete";
    case Coverage::invalid_words:
        return "invalidWords";
    case Coverage::uncertain:
        return "uncertain";
    }
    throw std::logic_error("Unknown coverage decision");
}

const char* orientation_status(const process_pdf::detail::TableOrientation& decision) {
    if (!decision.correction) return "undetermined";
    return *decision.correction == image::QuarterTurn::identity ? "upright" : "corrected";
}

Json orientation_record(const process_pdf::OrientationMetrics& record) {
    using Method = process_pdf::detail::OrientationMethod;
    const auto& d = record.decision;
    const auto& b = record.bounds;
    return {{"group", record.group},
            {"boundsPt", {{"x", b.x}, {"y", b.y}, {"width", b.width}, {"height", b.height}}},
            {"method", d.method == Method::native ? "native"
                       : d.method == Method::ocr  ? "ocr"
                                                  : "skipped"},
            {"status", orientation_status(d)},
            {"correctionCW", d.correction ? Json(*d.correction) : Json(nullptr)},
            {"reason", d.reason},
            {"samples", d.samples},
            {"votes", d.votes},
            {"reliableVotes", d.reliable_votes},
            {"abstentions", d.samples - d.reliable_votes},
            {"agreement", d.agreement},
            {"probeCalls", d.probe_calls},
            {"elapsedMs", record.milliseconds}};
}

namespace {
Json word_evidence(const process_pdf::WordEvidence& words) {
    const auto quality = words.quality();
    return {{"quality", quality == process_pdf::WordQuality::absent       ? "absent"
                        : quality == process_pdf::WordQuality::suspicious ? "suspicious"
                                                                          : "potentiallyUsable"},
            {"usable", words.usable},
            {"blank", words.blank},
            {"invalidBoxes", words.invalid_boxes},
            {"invalidUtf8", words.invalid_utf8},
            {"replacement", words.replacement},
            {"outsidePage", words.outside_page},
            {"duplicates", words.duplicates},
            {"overlaps", words.overlaps}};
}

Json coverage_counts(const std::vector<process_pdf::TableCoverage>& tables) {
    Json counts;
    for (auto state : {Coverage::reliable_native, Coverage::confirmed_empty, Coverage::missing_text,
                       Coverage::incomplete, Coverage::invalid_words, Coverage::uncertain})
        counts[coverage_name(state)] = size_t{};
    for (const auto& table : tables)
        for (const auto& cell : table.cells)
            ++counts.at(coverage_name(cell.state)).get_ref<Json::number_unsigned_t&>();
    return counts;
}

Json counts(const process_pdf::PageResult& result, const process_pdf::PageMetrics& page) {
    size_t exported_cells = 0;
    for (const auto& table : result.tables)
        for (const auto& row : table) exported_cells += row.size();
    const auto attempted = page.ocr_calls - page.ocr_retries;
    size_t native = 0, corrected = 0, upright = 0;
    for (const auto& record : page.orientations) {
        const auto& d = record.decision;
        if (!d.correction) continue;
        native += d.method == process_pdf::detail::OrientationMethod::native;
        if (*d.correction == image::QuarterTurn::identity)
            ++upright;
        else
            ++corrected;
    }
    return {{"orientationTables", page.orientations.size()},
            {"uprightTables", upright},
            {"correctedTables", corrected},
            {"undeterminedTables", page.orientations.size() - upright - corrected},
            {"nativeDecisions", native},
            {"probeCalls", page.probe_calls},
            {"detectedCells", page.detected_cells},
            {"exportedTables", result.tables.size()},
            {"exportedCells", exported_cells},
            {"mappedWords", page.mapped_words},
            {"omittedNativeWords", result.stats.omitted_words},
            {"noMappedWords", page.no_mapped_words},
            {"replacementCells", page.replacement_cells},
            {"ocrCalls", page.ocr_calls},
            {"nativeCells", page.native_cells},
            {"ocrCells", attempted},
            {"acceptedOcrCells", page.accepted_ocr_cells},
            {"skippedCells", page.detected_cells - page.native_cells - attempted},
            {"skippedEmpty", page.skipped_empty},
            {"retriedCells", page.retried_cells},
            {"ocrRetries", page.ocr_retries},
            {"recoveredPaleCells", page.recovered_pale_cells},
            {"recognizedPaleCells", page.recognized_pale_cells},
            {"changedRetryCells", page.changed_retry_cells}};
}

void add_counts(Json& totals, const Json& counts) {
    for (const auto& [key, count] : counts.items())
        totals.at(key).get_ref<Json::number_unsigned_t&>() += count.get<size_t>();
}
} // namespace

MetricTotals::MetricTotals() : totals_(counts({}, {})) {
    totals_["coverage"] = coverage_counts({});
    totals_["textSourcePages"] = {{"none", 0u}, {"native", 0u}, {"ocr", 0u}, {"mixed", 0u}};
    for (auto key : {"sourcePages", "retainedPages", "rejectedPages", "retainedEmptyPages",
                     "exportedPages", "lightPages", "fullPages", "fallbackPages"})
        totals_[key] = size_t{};
}

Json MetricTotals::add(const process_pdf::PageResult& result,
                       const process_pdf::PageMetrics& page) {
    auto detail = counts(result, page);
    add_counts(totals_, detail);
    const auto increment = [](Json& count) { return ++count.get_ref<Json::number_unsigned_t&>(); };
    detail["sourcePage"] = increment(totals_.at("sourcePages"));
    detail["kept"] = result.kept;
    detail["retainedPage"] =
        result.kept ? Json(increment(totals_.at("retainedPages"))) : Json(nullptr);
    const auto status = !result.kept            ? "rejected"
                        : result.tables.empty() ? "retainedEmpty"
                                                : "exported";
    detail["status"] = status;
    increment(totals_.at(std::string(status) + "Pages"));

    const auto& grid = page.grid_decision;
    if (result.kept)
        detail["gridMethod"] = grid.borderless ? "borderless"
                               : page.adaptive ? "adaptive"
                                               : "fixed";
    detail["gridPath"] = grid.lightweight ? "light" : "full";
    detail["gridFallback"] = grid.fallback.empty() ? Json(nullptr) : Json(grid.fallback);
    increment(totals_.at(grid.lightweight ? "lightPages" : "fullPages"));
    if (!grid.fallback.empty()) increment(totals_.at("fallbackPages"));

    detail["textMode"] = page.text_mode == process_pdf::TextMode::native ? "native" : "automatic";
    const auto source = page.native_cells ? (page.accepted_ocr_cells ? "mixed" : "native")
                                          : (page.accepted_ocr_cells ? "ocr" : "none");
    detail["textSource"] = source;
    increment(totals_.at("textSourcePages").at(source));
    detail["textLayer"] = nullptr;
    if (page.text_layer)
        detail["textLayer"] = {{"page", word_evidence(page.text_layer->page)},
                               {"assigned", word_evidence(page.text_layer->assigned)}};
    detail["coverage"] = nullptr;
    if (!page.coverage.empty()) {
        detail["coverage"] = coverage_counts(page.coverage);
        add_counts(totals_.at("coverage"), detail.at("coverage"));
    }
    return detail;
}
} // namespace parsing::debug
