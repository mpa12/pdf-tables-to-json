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

Json attempt_record(const Attempt& attempt) {
    auto words = Json::array();
    for (const auto& word : attempt.words) {
        const bool valid = std::isfinite(word.confidence) && word.confidence >= 0;
        words.push_back({{"text", word.text},
                         {"bounds", rectangle(word.box)},
                         {"confidence", valid ? Json(word.confidence) : Json(nullptr)}});
    }
    const auto mean = attempt.confidence();
    const auto prep = attempt.preparation == Preparation::Cleaned ? "cleaned"
                      : attempt.preparation == Preparation::Gray  ? "gray"
                                                                  : "otsu";
    Json reason;
    if (attempt.reason == RetryReason::column) reason = "column";
    if (attempt.reason == RetryReason::doubtful) reason = "doubtful";
    return {{"mode", mode_name(attempt.mode)},
            {"preparation", prep},
            {"crop", rectangle(attempt.crop)},
            {"rawText", attempt.text},
            {"words", std::move(words)},
            {"displayConfidence", mean ? Json(*mean) : Json(nullptr)},
            {"score", attempt.score},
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
    const bool native = trace.outcome == Outcome::native;
    const auto source = native ? "native" : trace.attempts.empty() ? "skipped" : "ocr";
    return {{"id", cell_id(table, i)},
            {"row", range ? Json(range->row + 1) : Json(nullptr)},
            {"column", range ? Json(range->column + 1) : Json(nullptr)},
            {"rowspan", range ? Json(range->rowspan) : Json(nullptr)},
            {"colspan", range ? Json(range->colspan) : Json(nullptr)},
            {"bounds", rectangle(cell.bounds, pdf::pixels_per_point(pdf::default_dpi))},
            {"source", source},
            {"nativeRejected", trace.native_rejected},
            {"nativeRejectionReason", trace.native_rejection_reason.empty()
                                          ? Json(nullptr)
                                          : Json(trace.native_rejection_reason)},
            {"recovered", trace.recovered},
            {"pale", trace.pale},
            {"outcome", outcome_name(trace.outcome)},
            {"accepted", native || trace.outcome == Outcome::accepted},
            {"attempts", std::move(attempts)},
            {"chosenAttempt", trace.chosen ? Json(*trace.chosen) : Json(nullptr)},
            {"exportPosition", nullptr},
            {"finalText", nullptr}};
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
        records.push_back({{"id", "T" + std::to_string(t + 1)},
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

Json totals(const std::vector<process_pdf::PageMetrics>& metrics) {
    process_pdf::PageMetrics sum;
    for (const auto& page : metrics) {
        sum.detected_cells += page.detected_cells;
        sum.native_cells += page.native_cells;
        sum.skipped_empty += page.skipped_empty;
        sum.recovered_pale_cells += page.recovered_pale_cells;
        sum.recognized_pale_cells += page.recognized_pale_cells;
        sum.ocr_calls += page.ocr_calls;
        sum.ocr_retries += page.ocr_retries;
        sum.retried_cells += page.retried_cells;
        sum.changed_retry_cells += page.changed_retry_cells;
    }
    return {
        {"detectedCells", sum.detected_cells},
        {"nativeCells", sum.native_cells},
        {"ocrCells", sum.ocr_calls - sum.ocr_retries},
        {"skippedCells", sum.detected_cells - sum.native_cells - (sum.ocr_calls - sum.ocr_retries)},
        {"skippedEmpty", sum.skipped_empty},
        {"recoveredPaleCells", sum.recovered_pale_cells},
        {"recognizedPaleCells", sum.recognized_pale_cells},
        {"ocrCalls", sum.ocr_calls},
        {"ocrRetries", sum.ocr_retries},
        {"retriedCells", sum.retried_cells},
        {"changedRetryCells", sum.changed_retry_cells}};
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

void Report::append(const PageInfo& page, const tables_to_json::Grid& grid, const CellTraces& cells,
                    const tables_to_json::ExportMap& mapping,
                    const std::vector<tables_to_json::Table>& tables) {
    const auto status = !page.kept ? "rejected" : tables.empty() ? "retainedEmpty" : "exported";
    if (pages_) report_.stream << ',';
    Json detail{{"sourcePage", ++pages_},
                {"retainedPage", page.kept ? Json(++retained_) : Json(nullptr)},
                {"status", status},
                {"gridMethod", page.adaptive ? "adaptive" : "fixed"},
                {"adaptiveEvaluated", page.adaptive_evaluated},
                {"reconstructed", page.reconstructed},
                {"rotationDegrees", page.rotation},
                {"dpi", pdf::default_dpi},
                {"alignedSize", {{"width", page.size.width}, {"height", page.size.height}}},
                {"tables", table_records(page, grid, cells, mapping, tables, tables_)}};
    report_.stream << detail << '\n';
    tables_ += tables.size();
}

void Report::publish(const std::filesystem::path& input,
                     const process_pdf::ProcessingResult& result,
                     const std::vector<process_pdf::PageMetrics>& metrics) {
    if (pages_ != result.size() || pages_ != metrics.size())
        throw std::logic_error("Mismatched diagnostic page counts");
    size_t retained = 0, exported = 0, values = 0;
    for (const auto& page : result) {
        if (!page.kept) continue;
        ++retained;
        exported += page.tables.size();
        for (const auto& table : page.tables)
            for (const auto& row : table) values += row.size();
    }
    if (retained != retained_ || exported != tables_)
        throw std::logic_error("Mismatched diagnostic export counts");
    auto summary = totals(metrics);
    summary["exportedCells"] = values;
    summary["input"] = input.filename().string();
    summary["sourcePages"] = pages_;
    summary["retainedPages"] = retained_;
    summary["exportedTables"] = tables_;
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
