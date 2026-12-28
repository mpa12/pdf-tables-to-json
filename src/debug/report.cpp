#include "debug/report.h"
#include "debug/ocr_labels.h"
#include "debug/table_order.h"
#include "pdf/coordinates.h"
#include <nlohmann/json.hpp>
#include <cmath>
#include <stdexcept>

namespace parsing::debug {
namespace {
using Json = nlohmann::json;
using tables_to_json::Confidence;
using tables_to_json::GridCell;
using text_layer_pdf::Preparation;

Json rectangle(const cv::Rect2d& box, double scale = 1) {
    return {{"x", box.x * scale},
            {"y", box.y * scale},
            {"width", box.width * scale},
            {"height", box.height * scale}};
}

Json artifact_records(const std::vector<scan_artifacts::Band>& bands) {
    auto records = Json::array();
    for (const auto& band : bands) {
        const bool vertical = band.orientation == scan_artifacts::Orientation::vertical;
        auto spans = Json::array();
        for (const auto& span : band.spans) spans.push_back(rectangle(span));
        records.push_back({{"orientation", vertical ? "vertical" : "horizontal"},
                           {"bounds", rectangle(band.bounds)},
                           {"width", band.width()},
                           {"background", band.background},
                           {"strength", band.strength},
                           {"spans", std::move(spans)}});
    }
    return records;
}

Json attempt_record(const Attempt& attempt) {
    auto words = Json::array();
    for (const auto& word : attempt.words) {
        const bool valid = std::isfinite(word.confidence) && word.confidence >= 0;
        words.push_back({{"text", word.text},
                         {"bounds", rectangle(word.box)},
                         {"confidence", valid ? Json(word.confidence) : Json(nullptr)}});
        if (!word.symbols.empty()) {
            auto& symbols = words.back()["symbolBounds"];
            for (const auto& symbol : word.symbols) symbols.push_back(rectangle(symbol));
        }
    }
    const auto mean = attempt.confidence();
    const auto prep = attempt.preparation == Preparation::Cleaned     ? "cleaned"
                      : attempt.preparation == Preparation::Gray      ? "gray"
                      : attempt.preparation == Preparation::Corrected ? "corrected"
                                                                      : "otsu";
    Json reason;
    if (attempt.reason == RetryReason::artifact) reason = "artifact";
    if (attempt.reason == RetryReason::column) reason = "column";
    if (attempt.reason == RetryReason::doubtful) reason = "doubtful";
    return {{"mode", mode_name(attempt.mode)},
            {"preparation", prep},
            {"crop", rectangle(attempt.crop)},
            {"rawText", attempt.text},
            {"words", std::move(words)},
            {"displayConfidence", mean ? Json(*mean) : Json(nullptr)},
            {"score", attempt.score},
            {"inkCoverage", attempt.coverage},
            {"doubtful", attempt.doubtful},
            {"belowConfidence", attempt.below_confidence},
            {"retryReason", reason}};
}

const char* outcome_name(Outcome outcome) {
    switch (outcome) {
    case Outcome::outside:
        return "outside";
    case Outcome::native:
        return "native";
    case Outcome::no_mapped_words:
        return "noMappedWords";
    case Outcome::confirmed_empty:
        return "confirmedEmpty";
    case Outcome::recovery_failed:
        return "recoveryFailed";
    case Outcome::empty_layout:
        return "emptyLayout";
    case Outcome::no_words:
        return "noWords";
    case Outcome::rejected:
        return "belowConfidence";
    case Outcome::clipped:
        return "clipped";
    case Outcome::accepted:
        return "accepted";
    }
    throw std::logic_error("Unknown reading outcome");
}

Json cell_record(const OrderedTable& table, size_t i, const CellTrace& trace) {
    const auto& cell = *table.cells[i];
    const auto& range = cell.range;
    auto attempts = Json::array();
    for (const auto& attempt : trace.attempts) attempts.push_back(attempt_record(attempt));
    Json artifact;
    if (trace.artifact) {
        auto evidence = Json::array();
        for (const auto& box : trace.artifact->evidence) evidence.push_back(rectangle(box));
        artifact = {{"evidence", std::move(evidence)}, {"decision", trace.artifact->decision}};
    }
    const bool native = trace.outcome == Outcome::native;
    const auto source = native ? "native" : trace.attempts.empty() ? "skipped" : "ocr";
    return {
        {"id", cell_id(table, i)},
        {"row", range ? Json(range->row + 1) : Json(nullptr)},
        {"column", range ? Json(range->column + 1) : Json(nullptr)},
        {"rowspan", range ? Json(range->rowspan) : Json(nullptr)},
        {"colspan", range ? Json(range->colspan) : Json(nullptr)},
        {"bounds", rectangle(cell.bounds, pdf::pixels_per_point(pdf::default_dpi))},
        {"source", source},
        {"mappedWords", trace.mapped_words},
        {"nativeText", trace.mapped_words ? Json(trace.native_text) : Json(nullptr)},
        {"coverage", trace.coverage ? Json(coverage_name(trace.coverage->state)) : Json(nullptr)},
        {"coverageReason", trace.coverage ? Json(trace.coverage->reason) : Json(nullptr)},
        {"nativeRejected", trace.native_rejected},
        {"nativeRejectionReason", trace.native_rejection_reason.empty()
                                      ? Json(nullptr)
                                      : Json(trace.native_rejection_reason)},
        {"recovered", trace.recovered},
        {"pale", trace.pale},
        {"outcome", outcome_name(trace.outcome)},
        {"accepted", native || trace.outcome == Outcome::accepted},
        {"attempts", std::move(attempts)},
        {"artifact", std::move(artifact)},
        {"chosenAttempt", trace.chosen ? Json(*trace.chosen) : Json(nullptr)},
        {"exportPosition", nullptr},
        {"finalText", nullptr}};
}

const char* probe_reason(text_layer_pdf::ProbeReason reason) {
    using Reason = text_layer_pdf::ProbeReason;
    switch (reason) {
    case Reason::Decisive:
        return "decisive";
    case Reason::Empty:
        return "empty";
    case Reason::Weak:
        return "weak";
    case Reason::Symmetric:
        return "symmetric";
    case Reason::Ambiguous:
        return "ambiguous";
    }
    throw std::logic_error("Unknown orientation probe reason");
}

Json orientation_detail(const OrientationDetail& detail, const OrderedTable& table,
                        const std::vector<GridCell>& group,
                        const std::unordered_map<const GridCell*, size_t>& by_cell) {
    using Axis = text_layer_pdf::TextAxis;
    auto record = orientation_record(detail.record);
    record["nativeReason"] = detail.trace.native_reason;
    const auto sample = [&](size_t physical, std::optional<image::QuarterTurn> vote) -> Json {
        const auto i = by_cell.at(&group.at(physical));
        return {{"cellIndex", i},
                {"cellId", cell_id(table, i)},
                {"voteCW", vote ? Json(*vote) : Json(nullptr)}};
    };
    auto& native = record["nativeSamples"] = Json::array();
    for (const auto& entry : detail.trace.native)
        native.push_back(sample(entry.cell, entry.correction));
    auto& probes = record["probes"] = Json::array();
    for (const auto& [cell, probe] : detail.trace.probes) {
        auto item = sample(cell.cell, probe.correction);
        item["axis"] = cell.hint.axis == Axis::Horizontal ? "horizontal"
                       : cell.hint.axis == Axis::Vertical ? "vertical"
                                                          : "unknown";
        item["crop"] = rectangle(cell.crop);
        item["reason"] = probe_reason(probe.reason);
        item["calls"] = probe.calls;
        for (auto score : probe.scores)
            item["scores"].push_back(score ? Json(*score) : Json(nullptr));
        probes.push_back(std::move(item));
    }
    return record;
}

Json table_records(const PageInfo& page, const tables_to_json::Grid& grid, const CellTraces& cells,
                   const tables_to_json::ExportMap& mapping,
                   const std::vector<tables_to_json::Table>& tables, size_t offset) {
    const auto ordered = ordered_tables(grid, page.confidence);
    auto records = Json::array();
    std::unordered_map<size_t, size_t> by_group;
    std::unordered_map<const GridCell*, size_t> by_cell;
    for (size_t t = 0; t < ordered.size(); ++t) {
        const auto& table = ordered[t];
        by_group.emplace(table.group, t);
        Json structure;
        if (table.confidence == Confidence::strong) structure = "strong";
        if (table.confidence == Confidence::ambiguous) structure = "ambiguous";
        if (table.confidence == Confidence::unlikely) structure = "unlikely";
        auto details = Json::array();
        for (size_t i = 0; i < table.cells.size(); ++i) {
            by_cell.emplace(table.cells[i], i);
            details.push_back(cell_record(table, i, cells.at(table.cells[i])));
        }
        Json orientation;
        if (const auto it = page.orientations.find(table.group); it != page.orientations.end())
            orientation = orientation_detail(it->second, table, grid.at(table.group), by_cell);
        records.push_back({{"id", "T" + std::to_string(t + 1)},
                           {"group", table.group},
                           {"orientation", std::move(orientation)},
                           {"exportIndex", nullptr},
                           {"rows", table.rows ? Json(table.rows) : Json(nullptr)},
                           {"columns", table.columns ? Json(table.columns) : Json(nullptr)},
                           {"physicalCells", table.cells.size()},
                           {"structure", structure},
                           {"cells", std::move(details)}});
    }
    // Join by the original physical identity, never by a sorted index, text or range.
    for (size_t t = 0; t < tables.size(); ++t) {
        const auto& layout = mapping.at(t);
        auto& table = records.at(by_group.at(layout.group));
        table["exportIndex"] = offset + t;
        for (size_t r = 0; r < tables[t].size(); ++r) {
            for (size_t i = 0; i < tables[t][r].size(); ++i) {
                auto& cell = table.at("cells").at(by_cell.at(layout.rows.at(r).at(i)));
                cell["exportPosition"] = {r, i};
                cell["finalText"] = tables[t][r][i];
            }
        }
    }
    return records;
}

} // namespace

Report::JsonFile::JsonFile(const std::filesystem::path& path)
    : output(path), temporary(io::Temporary::file(path.string() + ".tmp.XXXXXX",
                                                  "Cannot create diagnostic JSON")) {
    io::prepare_output(output);
    stream.exceptions(std::ios::failbit | std::ios::badbit);
    stream.open(temporary.path(), std::ios::binary);
}

void Report::JsonFile::publish() {
    stream.close();
    std::ifstream input(temporary.path(), std::ios::binary);
    if (!input || !Json::accept(input) || input.bad())
        throw std::runtime_error("Invalid diagnostic JSON: " + output.string());
    io::publish(temporary.path(), output);
}

Report::Report(const std::filesystem::path& run)
    : report_(run / "report.json"), result_(run / "20_result.json") {
    report_.stream << R"({"pages":[)";
}

void Report::capture(const PageInfo& page, const tables_to_json::Grid& grid,
                     const CellTraces& cells, const tables_to_json::ExportMap& mapping,
                     const std::vector<tables_to_json::Table>& tables) {
    if (!pending_.is_null()) throw std::logic_error("Unfinished diagnostic page");
    if (page.kept) ++retained_;
    pending_ = {{"gridMethod", page.adaptive ? "adaptive" : "fixed"},
                {"adaptiveEvaluated", page.adaptive_evaluated},
                {"reconstructed", page.reconstructed},
                {"rotationDegrees", page.rotation},
                {"scanArtifacts", artifact_records(page.artifacts)},
                {"dpi", pdf::default_dpi},
                {"alignedSize", {{"width", page.size.width}, {"height", page.size.height}}},
                {"tables", table_records(page, grid, cells, mapping, tables, tables_)}};
    tables_ += tables.size();
}

void Report::append(const process_pdf::PageResult& result,
                    const process_pdf::PageMetrics& metrics) {
    if (pending_.is_null()) throw std::logic_error("Missing diagnostic page");
    pending_.update(metrics_.add(result, metrics));
    if (pages_++) report_.stream << ',';
    // Invalid bytes in rejected PDF text must not prevent a valid OCR result.
    report_.stream << pending_.dump(-1, ' ', false, Json::error_handler_t::replace) << '\n';
    pending_ = nullptr;
}

void Report::publish(const std::filesystem::path& input,
                     const process_pdf::ProcessingResult& result) {
    if (pages_ != result.size() || !pending_.is_null())
        throw std::logic_error("Mismatched diagnostic page counts");
    auto summary = metrics_.summary();
    if (summary.at("retainedPages") != retained_ || summary.at("exportedTables") != tables_)
        throw std::logic_error("Mismatched diagnostic export counts");
    summary["input"] = input.filename().string();
    summary["elapsedMs"] =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start_)
            .count();
    report_.stream << ']';
    for (const auto& [key, value] : summary.items())
        report_.stream << ',' << Json(key) << ':' << value;
    report_.stream << "}\n";
    report_.publish();
    process_pdf::write_result(result_.stream, result);
    result_.publish();
}
} // namespace parsing::debug
