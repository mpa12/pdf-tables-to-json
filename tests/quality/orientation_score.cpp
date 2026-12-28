#include "report.h"
#include <array>
#include <map>
#include <set>
#include <stdexcept>

namespace quality {
namespace {
using Json = nlohmann::json;
using parsing::process_pdf::OrientationMetrics;

Json rate(size_t n, size_t total) {
    if (!total) return nullptr;
    return static_cast<double>(n) / total;
}

struct Counts {
    size_t expected = 0, matched = 0, correct = 0, rotated = 0, unknown = 0;

    void add(const OrientationMetrics* record, int turn) {
        ++expected;
        if (!record) return;
        ++matched;
        const auto vote = record->decision.correction;
        if (!vote) {
            ++unknown;
            return;
        }
        rotated += *vote != parsing::image::QuarterTurn::identity;
        correct += static_cast<int>(*vote) == turn;
    }

    Json report(bool informative = true) const {
        Json result = {{"expected", expected},
                       {"matched", matched},
                       {"rotated", rotated},
                       {"undetermined", unknown},
                       {"undeterminedRate", rate(unknown, matched)}};
        if (informative) {
            result["correct"] = correct;
            result["accuracy"] = rate(correct, expected);
        }
        return result;
    }
};

struct Label {
    size_t page;
    std::string id;
    cv::Point2d center;
    bool informative;
    int turn;
    const OrientationMetrics* candidate = nullptr;
};

Label parse(const Json& item, size_t pages) {
    const auto& page = item.at("sourcePage");
    const auto& turn = item.at("correctionCW");
    const auto& center = item.at("center");
    if (!page.is_number_integer() || page < 1 || page > pages || !turn.is_number_integer() ||
        (turn != 0 && turn != 90 && turn != 180 && turn != 270) || !center.is_array() ||
        center.size() != 2 || !center[0].is_number() || !center[1].is_number() ||
        !item.at("informative").is_boolean() || !item.at("id").is_string() || item.at("id") == "")
        throw std::invalid_argument("Invalid physical orientation label");
    return {page.get<size_t>(),
            item.at("id").get<std::string>(),
            {center[0], center[1]},
            item.at("informative").get<bool>(),
            turn.get<int>()};
}
} // namespace

Json score_orientations(const std::vector<parsing::process_pdf::PageMetrics>& pages,
                        const Json& labels) {
    if (!labels.is_array()) throw std::invalid_argument("Expected orientation label array");
    // Require a unique match in both directions. Never award a merged group to whichever
    // label came first, or pick a prediction based on agreement with the expected turn.
    std::vector<Label> expected;
    std::set<std::pair<size_t, std::string>> ids;
    std::map<const OrientationMetrics*, size_t> hits;
    for (const auto& item : labels) {
        auto& label = expected.emplace_back(parse(item, pages.size()));
        if (!ids.emplace(label.page, label.id).second)
            throw std::invalid_argument("Duplicate orientation label on source page");
        size_t candidates = 0;
        for (const auto& record : pages[label.page - 1].orientations) {
            if (!record.bounds.contains(label.center)) continue;
            ++hits[&record];
            ++candidates;
            label.candidate = &record;
        }
        if (candidates != 1) label.candidate = nullptr;
    }

    Counts informative, ambiguous, tilted;
    std::array<Counts, 4> turns{};
    auto matches = Json::array();
    std::set<const OrientationMetrics*> used;
    for (const auto& label : expected) {
        const auto* record = label.candidate;
        if (record && hits.at(record) != 1) record = nullptr;
        if (record) used.insert(record);
        matches.push_back(
            {{"sourcePage", label.page},
             {"id", label.id},
             {"informative", label.informative},
             {"expectedCW", label.turn},
             {"group", record ? Json(record->group) : Json(nullptr)},
             {"actualCW", record && record->decision.correction ? Json(*record->decision.correction)
                                                                : Json(nullptr)}});
        if (!label.informative) {
            ambiguous.add(record, label.turn);
            continue;
        }
        informative.add(record, label.turn);
        turns.at(label.turn / 90).add(record, label.turn);
        if (label.turn) tilted.add(record, label.turn);
    }
    auto extras = Json::array();
    for (size_t i = 0; i < pages.size(); ++i)
        for (const auto& record : pages[i].orientations)
            if (!used.count(&record))
                extras.push_back({{"sourcePage", i + 1}, {"group", record.group}});
    Json by_turn;
    for (size_t i = 0; i < turns.size(); ++i) by_turn[std::to_string(i * 90)] = turns[i].report();
    return {{"informative", informative.report()},
            {"ambiguous", ambiguous.report(false)},
            {"byCorrectionCW", std::move(by_turn)},
            {"falseRotationRate", rate(turns[0].rotated, turns[0].matched)},
            {"correctionRate", rate(tilted.correct, tilted.expected)},
            {"missingTables", labels.size() - used.size()},
            {"extraTables", extras.size()},
            {"matches", std::move(matches)},
            {"extras", std::move(extras)}};
}
} // namespace quality
