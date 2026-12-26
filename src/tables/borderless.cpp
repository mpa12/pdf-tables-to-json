#include "tables/borderless.h"
#include "ocr/column_profile.h"
#include <array>
#include <algorithm>
#include <cmath>
#include <limits>

namespace parsing::tables_to_json::experimental {
namespace {
using text_layer_pdf::Content;
using Field = std::vector<Word>;
struct Row {
    double top, bottom, center, height;
    std::vector<Field> fields;
};

Row split(TextLine line) {
    Row row{line.words.front().top, line.words.front().bottom, line.center, line.height, {}};
    double common_top = row.top, common_bottom = row.bottom;
    for (auto& word : line.words) {
        common_top = std::max(common_top, word.top);
        common_bottom = std::min(common_bottom, word.bottom);
        row.top = std::min(row.top, word.top);
        row.bottom = std::max(row.bottom, word.bottom);
        if (row.fields.empty() || word.left - row.fields.back().back().right >= line.height)
            row.fields.emplace_back();
        row.fields.back().push_back(std::move(word));
    }
    if (common_bottom - common_top < 0.35 * line.height) row.fields.clear();
    return row;
}

// Poppler supplies word boxes, not a decimal tab stop. Estimate it only for ASCII numbers.
double decimal(const Field& field) {
    const auto& word = field.back();
    const auto pos = word.text.find_last_of(".,");
    if (pos == std::string::npos || !pos || pos + 1 == word.text.size() ||
        word.text.find_first_not_of("0123456789.,+-") != std::string::npos)
        return std::numeric_limits<double>::quiet_NaN();
    return word.left + (word.right - word.left) * (pos + 0.5) / word.text.size();
}

bool aligned(const std::vector<Row>& rows, size_t start, size_t end, size_t column) {
    std::array<double, 4> low{}, high{};
    for (size_t r = start; r < end; ++r) {
        const auto& field = rows[r].fields[column];
        const double left = field.front().left, right = field.back().right;
        const std::array<double, 4> anchors{left, right, (left + right) / 2, decimal(field)};
        if (r == start) low = high = anchors;
        for (size_t i = 0; i < anchors.size(); ++i) {
            if (!std::isfinite(anchors[i])) high[i] = std::numeric_limits<double>::infinity();
            low[i] = std::min(low[i], anchors[i]);
            high[i] = std::max(high[i], anchors[i]);
        }
    }
    for (size_t i = 0; i < low.size(); ++i)
        if (high[i] - low[i] <= 0.45 * rows[start].height) return true;
    return false;
}

bool consistent(const std::vector<Row>& rows, size_t first, size_t end) {
    const size_t columns = rows[first].fields.size();
    bool header = true;
    for (const auto& field : rows[first].fields)
        if (text_layer_pdf::classify(cell_text(field)) != Content::Text) header = false;
    const size_t start = first + header;
    if (end - start < 3) return false;
    bool typed = false;
    for (size_t c = 0; c < columns; ++c) {
        if (!aligned(rows, start, end, c)) return false;
        text_layer_pdf::ColumnProfile profile;
        for (size_t r = start; r < end; ++r) {
            const auto& field = rows[r].fields[c];
            const auto value = cell_text(field);
            if (field.size() > 5 || value.find("..") != std::string::npos ||
                text_layer_pdf::classify(value) == Content::Unknown)
                return false;
            profile.observe(value, r - start + 1);
        }
        const auto type = profile.type();
        if (type == Content::Mixed || type == Content::Unknown) return false;
        // A leading index and a trailing page number are weak evidence on their own.
        if (c && type != Content::Text &&
            (c + 1 < columns || (type != Content::Integer && type != Content::Identifier)))
            typed = true;
    }
    return typed;
}

// With all four outer rules missing, only the interior rectangle closes. Require
// a one-to-one match, including the original word boxes, before replacing it.
bool inner_grid(const std::vector<GridCell>& group, const std::vector<Row>& rows, size_t first,
                size_t end) {
    const size_t columns = rows[first].fields.size();
    if (group.empty() || group.size() != (end - first - 2) * (columns - 2)) return false;
    for (const auto& cell : group) {
        if (!cell.range || cell.range->rowspan != 1 || cell.range->colspan != 1 ||
            cell.range->row >= end - first - 2 || cell.range->column >= columns - 2)
            return false;
        const auto& field = rows[first + 1 + cell.range->row].fields[1 + cell.range->column];
        if (cell.words.size() != field.size()) return false;
        for (const auto& word : field) {
            if (std::none_of(cell.words.begin(), cell.words.end(), [&](const Word& other) {
                    return word.left == other.left && word.top == other.top &&
                           word.right == other.right && word.bottom == other.bottom;
                }))
                return false;
        }
    }
    return true;
}

std::vector<GridCell> virtual_cells(std::vector<Row>& rows, size_t first, size_t end, Grid& ruled) {
    const size_t columns = rows[first].fields.size();
    std::vector<double> left(columns, std::numeric_limits<double>::max());
    std::vector<double> right(columns, std::numeric_limits<double>::lowest());
    for (size_t r = first; r < end; ++r) {
        for (size_t c = 0; c < columns; ++c) {
            const auto& field = rows[r].fields[c];
            left[c] = std::min(left[c], field.front().left);
            right[c] = std::max(right[c], field.back().right);
        }
    }
    const cv::Rect2d bounds(left.front(), rows[first].top, right.back() - left.front(),
                            rows[end - 1].bottom - rows[first].top);
    auto fragment = ruled.end();
    for (auto it = ruled.begin(); it != ruled.end(); ++it) {
        if (std::none_of(it->begin(), it->end(),
                         [&](const GridCell& cell) { return !(cell.bounds & bounds).empty(); }))
            continue;
        if (fragment != ruled.end() || !inner_grid(*it, rows, first, end)) return {};
        fragment = it;
    }
    for (size_t c = 1; c < columns; ++c) {
        if (left[c] - right[c - 1] < 0.6 * rows[first].height) return {};
        left[c] = right[c - 1] = (left[c] + right[c - 1]) / 2;
    }
    if (!consistent(rows, first, end)) return {};
    std::vector<GridCell> cells;
    double top = bounds.y;
    for (size_t r = first; r < end; ++r) {
        const double bottom =
            r + 1 == end ? rows[r].bottom : (rows[r].bottom + rows[r + 1].top) / 2;
        for (size_t c = 0; c < columns; ++c)
            cells.push_back({{left[c], top, right[c] - left[c], bottom - top},
                             {},
                             std::move(rows[r].fields[c])});
        top = bottom;
    }
    index_cells(cells);
    if (fragment != ruled.end()) ruled.erase(fragment);
    return cells;
}
} // namespace

Grid borderless(std::vector<Word> words, Grid ruled) {
    std::vector<Row> rows;
    for (auto& line : make_lines(std::move(words))) rows.push_back(split(std::move(line)));
    for (size_t first = 0; first < rows.size();) {
        const auto& base = rows[first];
        size_t end = first + 1;
        while (base.fields.size() >= 2 && end < rows.size()) {
            const auto& row = rows[end];
            const double pitch = row.center - rows[end - 1].center;
            if (row.fields.size() != base.fields.size() || row.top < rows[end - 1].bottom ||
                std::abs(row.height - base.height) > 0.35 * base.height ||
                pitch > 3 * base.height ||
                std::abs(pitch - (rows[first + 1].center - base.center)) > 0.5 * base.height)
                break;
            ++end;
        }
        if (end - first >= 3) {
            auto cells = virtual_cells(rows, first, end, ruled);
            if (!cells.empty()) ruled.push_back(std::move(cells));
        }
        first = end;
    }
    return ruled;
}
} // namespace parsing::tables_to_json::experimental
