#include "vector_grid.h"
#include <algorithm>
#include <cmath>
#include <tuple>

namespace test_support::vector_grid {
namespace {
struct Rule {
    double axis, start, end, width;
};
using Rules = std::vector<Rule>;

bool normalize(const Page& page, const Primitive& obj, Rules& horizontal, Rules& vertical) {
    const auto& m = obj.transform;
    // Only axis-preserving affine maps (including swaps) and butt caps.
    if (!((m(0, 0) == 0 && m(1, 1) == 0 && m(0, 1) != 0 && m(1, 0) != 0) ||
          (m(0, 1) == 0 && m(1, 0) == 0 && m(0, 0) != 0 && m(1, 1) != 0)))
        return false;
    const auto& box = page.crop;
    const auto point = [&](cv::Point2d p) -> cv::Point2d {
        const auto q = m * cv::Vec3d(p.x, p.y, 1);
        const double x = q[0] - box.x, y = q[1] - box.y;
        switch (page.clockwise) {
        case 90:
            return {y, x};
        case 180:
            return {box.width - x, y};
        case 270:
            return {box.height - y, box.width - x};
        default:
            return {x, box.height - y};
        }
    };
    const auto a = point(obj.a), b = point(obj.b);
    const double dx = std::abs(a.x - b.x), dy = std::abs(a.y - b.y);
    if (!std::isfinite(dx) || !std::isfinite(dy)) return false;
    const bool across = dx > dy;
    double width;
    if (obj.paint == Paint::stroke && (dx == 0 || dy == 0)) {
        const int normal = obj.a.x == obj.b.x ? 0 : 1;
        width = obj.width * std::hypot(m(0, normal), m(1, normal));
    } else if (obj.paint == Paint::fill) {
        width = std::min(dx, dy);
    } else {
        return false;
    }
    if (!(width > 0 && width <= 2 && std::max(dx, dy) >= 3)) return false;
    const double axis = (across ? a.y + b.y : a.x + b.x) / 2;
    const double start = across ? std::min(a.x, b.x) : std::min(a.y, b.y);
    const double end = across ? std::max(a.x, b.x) : std::max(a.y, b.y);
    const bool along_x = across != (page.clockwise % 180 != 0);
    if (!(start >= 0 && end <= (along_x ? box.width : box.height) && axis >= width / 2 &&
          axis + width / 2 <= (along_x ? box.height : box.width)))
        return false;
    (across ? horizontal : vertical).push_back({axis, start, end, width});
    return true;
}

// Exact centerlines only. Never infer ink across even a sub-point gap.
std::vector<double> merge(Rules& rules) {
    std::sort(rules.begin(), rules.end(), [](const Rule& a, const Rule& b) {
        return std::tie(a.axis, a.start) < std::tie(b.axis, b.start);
    });
    Rules joined;
    std::vector<double> axes;
    for (const auto& rule : rules) {
        if (axes.empty() || axes.back() != rule.axis) {
            if (!axes.empty() && rule.axis - axes.back() < 3) return {};
            axes.push_back(rule.axis);
        } else if (joined.back().end >= rule.start) {
            if (joined.back().width != rule.width) return {};
            joined.back().end = std::max(joined.back().end, rule.end);
            continue;
        }
        joined.push_back(rule);
    }
    rules = std::move(joined);
    return axes;
}

// Each bit denotes an edge between adjacent intersections, not a page pixel.
using Edges = std::vector<std::vector<bool>>;
bool edges(const Rules& rules, const std::vector<double>& axes, const std::vector<double>& cross,
           Edges& result) {
    result.assign(axes.size(), std::vector<bool>(cross.size() - 1));
    for (const auto& rule : rules) {
        const auto first = std::lower_bound(cross.begin(), cross.end(), rule.start);
        const auto last = std::lower_bound(cross.begin(), cross.end(), rule.end);
        if (first == cross.end() || *first != rule.start || last == cross.end() ||
            *last != rule.end)
            return false;
        auto& line = result[std::lower_bound(axes.begin(), axes.end(), rule.axis) - axes.begin()];
        std::fill(line.begin() + (first - cross.begin()), line.begin() + (last - cross.begin()),
                  true);
    }
    return std::find(result.front().begin(), result.front().end(), false) == result.front().end() &&
           std::find(result.back().begin(), result.back().end(), false) == result.back().end();
}
} // namespace

std::optional<parsing::tables_to_json::Grid> reconstruct(const Page& page) {
    if (page.clockwise < 0 || page.clockwise >= 360 || page.clockwise % 90 != 0 ||
        !std::isfinite(page.crop.width) || !std::isfinite(page.crop.height) ||
        page.objects.size() > 512)
        return std::nullopt;
    Rules horizontal, vertical;
    for (const auto& obj : page.objects)
        if (!normalize(page, obj, horizontal, vertical)) return std::nullopt;
    const auto xs = merge(vertical), ys = merge(horizontal);
    Edges h, v;
    // Require one complete rectangle with internal dividers on both axes.
    if (xs.size() < 3 || ys.size() < 3 || !edges(horizontal, ys, xs, h) ||
        !edges(vertical, xs, ys, v))
        return std::nullopt;

    parsing::tables_to_json::Grid grid(1);
    auto& cells = grid.front();
    for (size_t y = 0; y + 1 < ys.size(); ++y) {
        for (size_t x = 0; x + 1 < xs.size(); ++x) {
            if (!h[y][x] || !v[x][y]) continue; // Only start at a top-left corner.
            size_t right = x + 1, bottom = y + 1;
            while (!v[right][y]) ++right;
            while (!h[bottom][x]) ++bottom;
            // Every outside edge must exist and every internal edge must be absent.
            for (size_t row = y; row < bottom; ++row) {
                if (!v[right][row]) return std::nullopt;
                for (size_t col = x; col < right; ++col) {
                    if (v[col][row] != (col == x) || h[row][col] != (row == y) || !h[bottom][col])
                        return std::nullopt;
                }
            }
            cells.push_back({{xs[x], ys[y], xs[right] - xs[x], ys[bottom] - ys[y]}, {}, {}});
        }
    }
    index_cells(cells);
    if (cells.empty() || !cells.front().range) return std::nullopt;
    return grid;
}
} // namespace test_support::vector_grid
