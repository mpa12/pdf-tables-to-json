#include "debug/geometry_pdf.h"
#include "debug/table_order.h"
#include "pdf/coordinates.h"
#include <algorithm>
#include <set>
#include <tuple>

namespace parsing::debug {
std::string cell_id(const OrderedTable& table, size_t index) {
    const auto& range = table.cells[index]->range;
    if (!range) return "P" + std::to_string(index + 1);
    return "R" + std::to_string(range->row + 1) + "C" + std::to_string(range->column + 1);
}

// Grid includes empty contour groups. Number only real tables, top to bottom,
// left to right, and use the same order in every view without moving cells.
std::vector<OrderedTable> ordered_tables(const tables_to_json::Grid& grid,
                                         const tables_to_json::GroupConfidence& confidence) {
    std::vector<OrderedTable> result;
    const auto earlier = [](const cv::Rect2d& a, const cv::Rect2d& b) {
        return std::tie(a.y, a.x) < std::tie(b.y, b.x);
    };
    for (size_t i = 0; i < grid.size(); ++i) {
        if (grid[i].empty()) continue;
        auto& table = result.emplace_back();
        table.group = i;
        if (i < confidence.size()) table.confidence = confidence[i];
        for (const auto& cell : grid[i]) {
            table.bounds |= cell.bounds;
            table.cells.push_back(&cell);
            if (!cell.range) continue;
            const auto& r = *cell.range;
            table.rows = std::max(table.rows, r.row + r.rowspan);
            table.columns = std::max(table.columns, r.column + r.colspan);
        }
        std::stable_sort(table.cells.begin(), table.cells.end(),
                         [&](auto* a, auto* b) { return earlier(a->bounds, b->bounds); });
    }
    std::stable_sort(result.begin(), result.end(),
                     [&](const auto& a, const auto& b) { return earlier(a.bounds, b.bounds); });
    return result;
}

namespace {
using tables_to_json::CellRange;
using tables_to_json::Confidence;
using tables_to_json::GridCell;
enum class View { tables, rows, columns, cells };

std::string summary(const OrderedTable& table) {
    const auto count = [](size_t n, const char* noun) {
        return std::to_string(n) + " " + noun + (n == 1 ? "" : "s");
    };
    auto description = table.rows ? count(table.rows, "row") + ", " + count(table.columns, "column")
                                  : std::string("unindexed");
    description += ", " + count(table.cells.size(), "cell");
    if (table.confidence == Confidence::strong) description += ", strong";
    if (table.confidence == Confidence::ambiguous) description += ", ambiguous";
    if (table.confidence == Confidence::unlikely) description += ", unlikely";
    return description;
}

void rectangle(cairo_t* cr, const cv::Rect2d& box, double inset = 0) {
    cairo_rectangle(cr, box.x + inset, box.y + inset, box.width - 2 * inset,
                    box.height - 2 * inset);
}

// Labels live inside actual contour interiors. Try the other corners before
// giving up; a missing label is preferable to obscuring the source text.
bool label(cairo_t* cr, const cv::Mat& aligned, const GridCell& cell, const std::string& text) {
    constexpr double scale = pdf::points_per_pixel(pdf::default_dpi);
    constexpr double padding = 1;
    cairo_text_extents_t ext{};
    cairo_text_extents(cr, text.c_str(), &ext);
    const auto interior = cell.interior & cv::Rect({}, aligned.size());
    const int width = cvCeil((ext.width + 2 * padding) / scale);
    const int height = cvCeil((ext.height + 2 * padding) / scale);
    if (width + 8 > interior.width || height + 8 > interior.height) return false;
    for (int y : {interior.y + 4, interior.br().y - height - 4}) {
        for (int x : {interior.x + 4, interior.br().x - width - 4}) {
            if (cv::countNonZero(aligned(cv::Rect(x, y, width, height)) < 225)) continue;
            cairo_set_source_rgba(cr, 1, 1, 1, 0.90);
            cairo_rectangle(cr, x * scale, y * scale, width * scale, height * scale);
            cairo_fill(cr);
            cairo_set_source_rgb(cr, 0.08, 0.10, 0.16);
            cairo_move_to(cr, x * scale + padding - ext.x_bearing,
                          y * scale + padding - ext.y_bearing);
            cairo_show_text(cr, text.c_str());
            return true;
        }
    }
    return false;
}

std::string range_label(const char* prefix, size_t index, size_t span) {
    auto text = prefix + std::to_string(index + 1);
    if (span > 1) text += std::string("–") + prefix + std::to_string(index + span);
    return text;
}

bool merged(const CellRange& range) {
    return range.rowspan > 1 || range.colspan > 1;
}

// A wide or tall cell can touch multiple neighbors of the same parity. Track
// physical neighbors across the current scanline instead of splitting spans.
class CellColors {
  public:
    Color next(const cv::Rect2d& box) {
        constexpr double tolerance = tables_to_json::grid_tolerance;
        std::array<bool, palette.size()> used{};
        active_.erase(std::remove_if(active_.begin(), active_.end(),
                                     [&](const auto& entry) {
                                         const auto& other = entry.first;
                                         if (other.br().y + tolerance < box.y) return true;
                                         if (other.br().x + tolerance >= box.x &&
                                             other.x <= box.br().x + tolerance)
                                             used[entry.second] = true;
                                         return false;
                                     }),
                      active_.end());
        size_t slot = 0;
        while (slot + 1 < used.size() && used[slot]) ++slot;
        active_.emplace_back(box, slot);
        return palette[slot];
    }

  private:
    std::vector<std::pair<cv::Rect2d, size_t>> active_;
};

void draw_table(cairo_t* cr, const cv::Mat& aligned, const OrderedTable& table, size_t index,
                View view) {
    const auto id = "T" + std::to_string(index + 1);
    const auto table_color = palette[index % palette.size()];
    CellColors colors;
    std::set<size_t> labeled;
    bool needs_id = true;
    for (size_t i = 0; i < table.cells.size(); ++i) {
        const auto* cell = table.cells[i];
        const auto& range = cell->range;
        Color fill = table_color;
        std::string text;
        if (view == View::cells) {
            fill = colors.next(cell->bounds);
            text = cell_id(table, i);
            if (range && merged(*range))
                text +=
                    "  " + std::to_string(range->rowspan) + "×" + std::to_string(range->colspan);
        } else if (view != View::tables && range) {
            const bool rows = view == View::rows;
            const auto axis = rows ? range->row : range->column;
            const auto span = rows ? range->rowspan : range->colspan;
            fill = palette[axis % palette.size()];
            if (span > 1 || labeled.insert(axis).second)
                text = range_label(rows ? "R" : "C", axis, span);
        }
        if (view == View::tables || view == View::cells || range) {
            rectangle(cr, cell->bounds);
            fill.paint(cr, 0.28);
            cairo_fill(cr);
        }
        if (view != View::tables) {
            cairo_save(cr);
            const bool special = view == View::cells && (!range || merged(*range));
            (special ? (range ? purple : red) : fill).paint(cr);
            cairo_set_line_width(cr, special ? 1.0 : 0.45);
            if (!range) {
                constexpr double dash[]{2, 1.5};
                cairo_set_dash(cr, dash, 2, 0);
            }
            rectangle(cr, cell->bounds, 0.6);
            cairo_stroke(cr);
            cairo_restore(cr);
        }
        if (needs_id && label(cr, aligned, *cell, text.empty() ? id : id + "  " + text))
            needs_id = false;
        else if (!text.empty())
            label(cr, aligned, *cell, text);
    }
    if (view == View::tables) {
        rectangle(cr, table.bounds);
        table_color.paint(cr);
        cairo_set_line_width(cr, 1.2);
        cairo_stroke(cr);
    }
}
} // namespace

void GeometryPdf::append_tables(const cv::Mat& aligned, const tables_to_json::Grid& grid,
                                const tables_to_json::GroupConfidence& confidence,
                                const std::string& status) {
    const auto tables = ordered_tables(grid, confidence);
    const auto append = [&](StagePdf& stage, View view, std::vector<std::string> notes) {
        stage.append(
            aligned, status,
            [&](cairo_t* cr) {
                cairo_select_font_face(cr, "DejaVu Sans", CAIRO_FONT_SLANT_NORMAL,
                                       CAIRO_FONT_WEIGHT_BOLD);
                cairo_set_font_size(cr, 5);
                for (size_t i = 0; i < tables.size(); ++i)
                    draw_table(cr, aligned, tables[i], i, view);
            },
            notes);
    };
    std::vector<std::string> descriptions;
    for (size_t i = 0; i < tables.size(); ++i)
        descriptions.push_back("T" + std::to_string(i + 1) + "   " + summary(tables[i]));
    if (tables.empty()) descriptions.emplace_back("No reconstructed tables");
    append(tables_, View::tables, std::move(descriptions));
    append(rows_, View::rows, {"R: logical row   Range: merged rows   Dashed: unindexed"});
    append(columns_, View::columns,
           {"C: logical column   Range: merged columns   Dashed: unindexed"});
    append(cells_, View::cells, {"Purple: merged (rows × columns)   Dashed red: unindexed"});
}
} // namespace parsing::debug
