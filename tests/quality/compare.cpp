#include "compare.h"
#include <algorithm>
#include <numeric>
#include <regex>
#include <stdexcept>
#include <string_view>

namespace quality {
namespace {
using Json = nlohmann::json;
using Text = Json::string_t;

// Parsed JSON has valid UTF-8. Keep each complete code point as a view.
std::vector<std::string_view> characters(const Text& value) {
    std::vector<std::string_view> result;
    for (size_t i = 0; i < value.size();) {
        const auto start = i++;
        while (i < value.size() && (value[i] & 0xc0) == 0x80) ++i;
        result.emplace_back(value.data() + start, i - start);
    }
    return result;
}

size_t distance(const std::vector<std::string_view>& a, const std::vector<std::string_view>& b) {
    std::vector<size_t> costs(b.size() + 1);
    std::iota(costs.begin(), costs.end(), 0);
    for (const auto ch : a) {
        auto diagonal = costs[0]++;
        for (size_t j = 1; j <= b.size(); ++j) {
            const auto next =
                std::min({costs[j] + 1, costs[j - 1] + 1, diagonal + (ch != b[j - 1])});
            diagonal = costs[j];
            costs[j] = next;
        }
    }
    return costs.back();
}

struct Counts {
    size_t rows = 0, cells = 0;
    std::vector<size_t> table_numbers;
    explicit Counts(const Json& document) {
        if (!document.is_array()) throw std::invalid_argument("Expected a table array");
        size_t page = 0, number = 0;
        for (const auto& entry : document) {
            const auto& id = entry.at("page");
            if (!id.is_number_integer() || id <= 0 || id < page || !entry.at("table").is_array())
                throw std::invalid_argument("Expected ordered positive pages and table arrays");
            if (id != page) number = 0;
            page = id.get<size_t>();
            table_numbers.push_back(++number);
            for (const auto& row : entry.at("table")) {
                if (!row.is_array()) throw std::invalid_argument("Expected a row array");
                ++rows;
                for (const auto& cell : row) {
                    if (!cell.is_string()) throw std::invalid_argument("Expected a cell string");
                    ++cells;
                }
            }
        }
    }
};

// Zero denotes a gap. Prefer matching exact sequences to a run of substitutions.
struct Pair {
    size_t left, right;
};
std::vector<Pair> align(const Json& a, const Json& b, bool tables = false) {
    const size_t n = a.size(), m = b.size();
    std::vector<Pair> path;
    if (a == b) {
        for (size_t i = 1; i <= n; ++i) path.push_back({i, i});
        return path;
    }
    auto substitution = [&](size_t i, size_t j) {
        const auto& x = a[i - 1];
        const auto& y = b[j - 1];
        if (x == y) return 0;
        if (!tables || x.at("page") == y.at("page")) {
            // Use shared nonempty labels to break ties between changed rows or tables.
            const auto& left = tables ? x.at("table") : x;
            const auto& right = tables ? y.at("table") : y;
            if (left.is_array()) {
                for (const auto& item : left)
                    if (item != "" && std::find(right.begin(), right.end(), item) != right.end())
                        return 2;
            }
            return 3;
        }
        // A dropped retained page can renumber all subsequent identical tables.
        return x.at("table") == y.at("table") ? 1 : 7;
    };
    // On a tie, prefer two text substitutions over deleting and inserting a cell.
    constexpr int gap = 3;
    std::vector<std::vector<int>> cost(n + 1, std::vector<int>(m + 1));
    for (size_t i = 0; i <= n; ++i) cost[i][0] = gap * i;
    for (size_t j = 0; j <= m; ++j) cost[0][j] = gap * j;
    for (size_t i = 1; i <= n; ++i)
        for (size_t j = 1; j <= m; ++j)
            cost[i][j] = std::min({cost[i - 1][j] + gap, cost[i][j - 1] + gap,
                                   cost[i - 1][j - 1] + substitution(i, j)});
    size_t i = n, j = m;
    while (i || j) {
        if (i && j && cost[i][j] == cost[i - 1][j - 1] + substitution(i, j))
            path.push_back({i--, j--});
        else if (i && cost[i][j] == cost[i - 1][j] + gap)
            path.push_back({i--, 0});
        else
            path.push_back({0, j--});
    }
    std::reverse(path.begin(), path.end());
    return path;
}

Json ratio(size_t numerator, size_t denominator) {
    if (!denominator) return nullptr;
    return static_cast<double>(numerator) / denominator;
}

struct Score {
    size_t matched = 0, correct_structure = 0, aligned = 0, exact = 0, errors = 0, chars = 0;
    size_t numeric = 0, numeric_exact = 0, filled = 0, lost = 0, missing_rows = 0, extra_rows = 0;
    Json differences = Json::array();

    void row(const Json& a, const Json& b, Json location, bool paired) {
        static const std::regex number(R"([+-]?([0-9]+|[0-9]{1,3}( [0-9]{3})+)([.,][0-9]+)?)");
        for (auto [i, j] : align(a, b)) {
            const Json x = i ? a[i - 1] : Json(nullptr);
            const Json y = j ? b[j - 1] : Json(nullptr);
            const bool is_number = i && std::regex_match(x.get_ref<const Text&>(), number);
            numeric += is_number;
            aligned += i && j;
            if (x == y) {
                ++exact;
                numeric_exact += is_number;
                chars += characters(x.get_ref<const Text&>()).size();
                continue;
            }
            const bool empty = x == "";
            lost += i && !empty && (!j || y == "");
            filled += i && empty && j;
            if (i && j) {
                const auto ref = characters(x.get_ref<const Text&>());
                chars += ref.size();
                errors += distance(ref, characters(y.get_ref<const Text&>()));
            }
            if (!paired) continue;
            location["column"] = i ? i : j;
            location["actualColumn"] = j ? Json(j) : Json(nullptr);
            location["expected"] = x;
            location["actual"] = y;
            location["type"] = !i        ? "extra_cell"
                               : !j      ? "missing_cell"
                               : empty   ? "filled_empty"
                               : y == "" ? "lost_text"
                                         : "text";
            differences.push_back(location);
        }
    }
};
} // namespace

Json compare(const Json& expected, const Json& actual) {
    const Counts ref(expected), got(actual);
    Score s;
    const auto empty = Json::array();
    for (auto [i, j] : align(expected, actual, true)) {
        const auto& a = i ? expected[i - 1].at("table") : empty;
        const auto& b = j ? actual[j - 1].at("table") : empty;
        Json loc = {{"page", i ? expected[i - 1].at("page") : actual[j - 1].at("page")},
                    {"table", i ? ref.table_numbers[i - 1] : got.table_numbers[j - 1]},
                    {"actualPage", j ? actual[j - 1].at("page") : Json(nullptr)},
                    {"actualTable", j ? Json(got.table_numbers[j - 1]) : Json(nullptr)},
                    {"actualRow", nullptr},
                    {"actualColumn", nullptr},
                    {"row", nullptr},
                    {"column", nullptr}};
        s.matched += i && j;
        bool correct = i && j && loc["page"] == loc["actualPage"];
        if (!correct) {
            auto diff = loc;
            diff["type"] = !i ? "extra_table" : !j ? "missing_table" : "page_changed";
            diff["expected"] = i ? a : Json(nullptr);
            diff["actual"] = j ? b : Json(nullptr);
            s.differences.push_back(diff);
        }
        for (auto [r, t] : align(a, b)) {
            const auto& x = r ? a[r - 1] : empty;
            const auto& y = t ? b[t - 1] : empty;
            correct = correct && r && t && x.size() == y.size();
            loc["row"] = r ? r : t;
            loc["actualRow"] = t ? Json(t) : Json(nullptr);
            s.missing_rows += !t;
            s.extra_rows += !r;
            if (i && j && (!r || !t)) {
                auto diff = loc;
                diff["type"] = r ? "missing_row" : "extra_row";
                diff["expected"] = r ? x : Json(nullptr);
                diff["actual"] = t ? y : Json(nullptr);
                s.differences.push_back(diff);
            }
            s.row(x, y, loc, r && t);
        }
        s.correct_structure += correct;
    }
    return {{"expectedTables", expected.size()},
            {"actualTables", actual.size()},
            {"foundTables", s.matched},
            {"missedTables", expected.size() - s.matched},
            {"extraTables", actual.size() - s.matched},
            {"correctStructureTables", s.correct_structure},
            {"structureAccuracy", ratio(s.correct_structure, expected.size())},
            {"expectedRows", ref.rows},
            {"actualRows", got.rows},
            {"missingRows", s.missing_rows},
            {"extraRows", s.extra_rows},
            {"expectedCells", ref.cells},
            {"actualCells", got.cells},
            {"alignedCells", s.aligned},
            {"missingCells", ref.cells - s.aligned},
            {"extraCells", got.cells - s.aligned},
            {"exactCells", s.exact},
            {"cellExactMatch", ratio(s.exact, ref.cells)},
            {"alignedCellExactMatch", ratio(s.exact, s.aligned)},
            {"characterErrors", s.errors},
            {"referenceCharacters", s.chars},
            {"cer", ratio(s.errors, s.chars)},
            {"numericCells", s.numeric},
            {"exactNumericCells", s.numeric_exact},
            {"numericAccuracy", ratio(s.numeric_exact, s.numeric)},
            {"filledEmptyCells", s.filled},
            {"lostNonemptyCells", s.lost},
            {"differences", std::move(s.differences)}};
}
} // namespace quality
