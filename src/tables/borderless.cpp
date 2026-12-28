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
    Field continuation{};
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

struct Alignment {
    bool left, right, center, decimal;
};

Alignment alignment(const std::vector<Row>& rows, size_t start, size_t end, size_t column) {
    std::array<double, 4> low{}, high{};
    bool first = true;
    for (size_t r = start; r < end; ++r) {
        const auto& field = rows[r].fields[column];
        if (field.empty()) continue;
        const double left = field.front().left, right = field.back().right;
        const std::array<double, 4> anchors{left, right, (left + right) / 2, decimal(field)};
        if (first) low = high = anchors;
        first = false;
        for (size_t i = 0; i < anchors.size(); ++i) {
            if (!std::isfinite(anchors[i])) high[i] = std::numeric_limits<double>::infinity();
            low[i] = std::min(low[i], anchors[i]);
            high[i] = std::max(high[i], anchors[i]);
        }
    }
    const auto fits = [&](size_t i) {
        return !first && high[i] - low[i] <= 0.45 * rows[start].height;
    };
    return {fits(0), fits(1), fits(2), fits(3)};
}

bool text_header(const Row& row) {
    return std::all_of(row.fields.begin(), row.fields.end(), [](const Field& field) {
        return text_layer_pdf::classify(cell_text(field)) == Content::Text;
    });
}

bool consistent(const std::vector<Row>& rows, size_t first, size_t end) {
    const size_t columns = rows[first].fields.size();
    const size_t start = first + text_header(rows[first]);
    const bool short_table = end - start == 2;
    bool typed = false;
    // Parallel text alone is ambiguous. Require distinct tab stops, including the header.
    bool text_tabs = columns >= 3 && start != first && !short_table;
    bool left = false, centered = false, right = false;
    for (size_t c = 0; c < columns; ++c) {
        const auto anchors = alignment(rows, short_table ? first : start, end, c);
        if (!anchors.left && !anchors.right && !anchors.center && !anchors.decimal) return false;
        text_layer_pdf::ColumnProfile profile;
        for (size_t r = first; r < end; ++r) {
            const auto& field = rows[r].fields[c];
            if (field.size() != 1) text_tabs = false;
            if (field.empty()) continue;
            const auto value = cell_text(field);
            const auto kind = text_layer_pdf::classify(value);
            if (field.size() > 5 || value.find("..") != std::string::npos ||
                kind == Content::Unknown)
                return false;
            if (r < start) continue;
            // Two records need a labelled price column with two explicit amounts.
            if (short_table && c == 0 && kind != Content::Text) return false;
            if (short_table && c + 1 == columns && kind != Content::Decimal &&
                kind != Content::Currency)
                return false;
            profile.observe(value, r - start + 1);
        }
        const auto type = profile.type();
        if (type == Content::Mixed || type == Content::Unknown) return false;
        if (type != Content::Text) text_tabs = false;
        if (text_tabs) {
            const auto tabs = alignment(rows, first, end, c);
            left |= tabs.left && !tabs.right;
            centered |= tabs.center && !tabs.left && !tabs.right;
            right |= tabs.right && !tabs.left;
        }
        // A leading index, dates on signatures and trailing page numbers are weak evidence.
        if (c && type != Content::Text && type != Content::Date &&
            (c + 1 < columns || (type != Content::Integer && type != Content::Identifier)))
            typed = true;
    }
    return typed || (text_tabs && left && centered && right);
}

// Keep the regular pitch check on full rows. Only bridge an isolated gap with
// matching anchors above and below it. Never fabricate a word for a blank.
bool bridge_gap(Row& prev, Row& row, const Row& next) {
    const double h = prev.height;
    if (prev.fields.size() != 3 || next.fields.size() != 3 || prev.fields[1].empty() ||
        row.fields.empty() || row.fields.size() > 2 || row.top < prev.bottom ||
        row.bottom > next.top || std::abs(row.height - h) > 0.35 * h)
        return false;
    const auto matches = [&](size_t field, size_t column) {
        const double x = row.fields[field].front().left;
        return std::abs(x - prev.fields[column].front().left) <= 0.45 * h &&
               std::abs(x - next.fields[column].front().left) <= 0.45 * h;
    };
    if (!matches(0, 0)) return false;
    const double pitch = next.center - prev.center;
    if (row.fields.size() == 2) {
        if (matches(1, 2) && std::abs(2 * row.center - prev.center - next.center) <= 0.5 * h &&
            pitch <= 6 * h)
            row.fields.insert(row.fields.begin() + 1, Field{});
        return false;
    }
    const auto text = cell_text(row.fields.front());
    if (row.center - prev.center > 1.25 * h ||
        next.center - row.center <= row.center - prev.center || pitch > 3 * h ||
        row.fields.front().size() > 5 || text.find("..") != std::string::npos ||
        text_layer_pdf::classify(text) != Content::Text || text_header(prev) ||
        text_layer_pdf::classify(cell_text(prev.fields.front())) != Content::Text)
        return false;
    prev.continuation = std::move(row.fields.front());
    prev.bottom = row.bottom;
    return true; // Only a continuation consumes the line.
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
            if (field.empty()) continue;
            left[c] = std::min(left[c], field.front().left);
            right[c] = std::max(right[c], field.back().right);
        }
        const auto& extra = rows[r].continuation;
        if (extra.empty()) continue;
        left[0] = std::min(left[0], extra.front().left);
        right[0] = std::max(right[0], extra.back().right);
    }
    if (!consistent(rows, first, end)) return {};
    // One centered heading must cross every gutter and follow the same pitch.
    Row* heading = nullptr;
    if (first && columns >= 3 && rows[first - 1].fields.size() == 1 && text_header(rows[first])) {
        auto& prior = rows[first - 1];
        const auto& title = prior.fields.front();
        const double h = rows[first].height;
        const double pitch = rows[first + 1].center - rows[first].center;
        if (prior.bottom <= rows[first].top && std::abs(prior.height - h) <= 0.35 * h &&
            std::abs(rows[first].center - prior.center - pitch) <= 0.5 * h &&
            title.front().left < right.front() && title.back().right > left.back() &&
            std::abs(title.front().left + title.back().right - left.front() - right.back()) <= h &&
            text_header(prior) && cell_text(title).find("..") == std::string::npos) {
            heading = &prior;
            left.front() = std::min(left.front(), title.front().left);
            right.back() = std::max(right.back(), title.back().right);
        }
    }
    const double y = heading ? heading->top : rows[first].top;
    const cv::Rect2d bounds(left.front(), y, right.back() - left.front(), rows[end - 1].bottom - y);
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
    std::vector<GridCell> cells;
    double top = bounds.y;
    if (heading) {
        top = (heading->bottom + rows[first].top) / 2;
        cells.push_back(
            {{bounds.x, y, bounds.width, top - y}, {}, std::move(heading->fields.front())});
    }
    for (size_t r = first; r < end; ++r) {
        const double bottom =
            r + 1 == end ? rows[r].bottom : (rows[r].bottom + rows[r + 1].top) / 2;
        for (auto& word : rows[r].continuation) rows[r].fields.front().push_back(std::move(word));
        for (size_t c = 0; c < columns; ++c)
            cells.push_back({{left[c], top, right[c] - left[c], bottom - top},
                             {},
                             std::move(rows[r].fields[c])});
        top = bottom;
    }
    // Export clusters sides within the shared tolerance. Do not retain a collapsed grid.
    for (const auto& cell : cells)
        if (cell.bounds.width <= grid_tolerance || cell.bounds.height <= grid_tolerance) return {};
    index_cells(cells);
    if (!cells.front().range) return {};
    if (fragment != ruled.end()) ruled.erase(fragment);
    return cells;
}
} // namespace

Grid borderless(std::vector<Word> words, Grid ruled) {
    std::vector<Row> rows;
    for (auto& line : make_lines(std::move(words))) rows.push_back(split(std::move(line)));
    size_t kept = 0;
    for (size_t i = 0; i < rows.size(); ++i) {
        if (kept && i + 1 < rows.size() && bridge_gap(rows[kept - 1], rows[i], rows[i + 1]))
            continue;
        if (kept != i) rows[kept] = std::move(rows[i]);
        ++kept;
    }
    rows.resize(kept);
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
