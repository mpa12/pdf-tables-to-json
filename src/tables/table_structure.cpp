#include "table_structure.h"
#include "pdf/coordinates.h"
#include "image/binarization.h"
#include <algorithm>
#include <map>
#include <set>
#include <utility>

namespace parsing::tables_to_json {
namespace {
using Point = std::pair<int, int>;
struct Vertex {
    std::vector<Point> neighbors;
    int horizontal = 0;
    bool visited = false;
    size_t cells = 0, shared = 0, length = 0, open = 0, supported = 0;
};
// Signed events split collinear sides at every endpoint. A detected stroke has
// no incident face until it overlaps a side of a reconstructed cell.
struct Event {
    int strokes = 0, faces = 0;
};
using Tracks = std::map<int, std::map<int, Event>>;
struct Span {
    int axis, start, end, faces;
    std::set<int> cuts;
};
std::vector<Span> spans(const Tracks& tracks) {
    std::vector<Span> result;
    for (const auto& [axis, events] : tracks) {
        int last = 0;
        Event active;
        for (const auto& [pos, change] : events) {
            if (active.strokes) result.push_back({axis, last, pos, active.faces, {last, pos}});
            active.strokes += change.strokes;
            active.faces += change.faces;
            last = pos;
        }
    }
    return result;
}

// Sweep across columns. Only visit horizontal spans crossing the current vertical range.
void split_crossings(std::vector<Span>& rows, std::vector<Span>& columns) {
    std::multimap<int, Span*> starts, stops;
    for (auto& row : rows) {
        starts.emplace(row.start, &row);
        stops.emplace(row.end, &row);
    }
    std::map<int, Span*> active;
    auto start = starts.begin(), stop = stops.begin();
    for (auto& col : columns) {
        while (start != starts.end() && start->first <= col.axis) {
            active[start->second->axis] = start->second;
            ++start;
        }
        while (stop != stops.end() && stop->first < col.axis) {
            auto it = active.find(stop->second->axis);
            if (it != active.end() && it->second == stop->second) active.erase(it);
            ++stop;
        }
        for (auto it = active.lower_bound(col.start); it != active.end() && it->first <= col.end;
             ++it) {
            it->second->cuts.insert(col.axis);
            col.cuts.insert(it->first);
        }
    }
}

struct Axis {
    std::vector<double> positions;
    int snap(double value) const {
        auto it = std::lower_bound(positions.begin(), positions.end(), value);
        if (it != positions.begin() && (it == positions.end() || value - it[-1] <= *it - value))
            --it;
        return cvRound(*it);
    }
};
} // namespace

std::vector<Structure> analyze_structure(const Grid& grid, const line_detection::Result& lines,
                                         const cv::Mat& mask, const cv::Mat& gray, double dpi,
                                         GroupConfidence* groups) {
    const double scale = pdf::pixels_per_point(dpi);
    const int tolerance = cvFloor(grid_tolerance * scale);
    enum class Origin { CellEdge, DetectedLine };
    struct Rule {
        double x1, y1, x2, y2;
        Origin origin;
    };
    std::vector<Rule> rules;
    std::vector<double> xs, ys;
    const auto add = [&](double x1, double y1, double x2, double y2, Origin origin) {
        rules.push_back({x1, y1, x2, y2, origin});
        xs.insert(xs.end(), {x1, x2});
        ys.insert(ys.end(), {y1, y2});
    };
    for (const auto& group : grid)
        for (const auto& cell : group) {
            const auto& b = cell.bounds;
            for (double y : {b.y, b.br().y}) add(b.x, y, b.br().x, y, Origin::CellEdge);
            for (double x : {b.x, b.br().x}) add(x, b.y, x, b.br().y, Origin::CellEdge);
        }
    for (const auto& line : lines.segments) {
        if (line.angle != 0) continue;
        const auto& e = line.endpoints;
        add(e[0] / scale, e[1] / scale, e[2] / scale, e[3] / scale, Origin::DetectedLine);
    }
    Axis x{grid_edges(std::move(xs))}, y{grid_edges(std::move(ys))};
    // Use the same point tolerance as export, then sample in pixel coordinates.
    for (auto& p : x.positions) p *= scale;
    for (auto& p : y.positions) p *= scale;
    Tracks horizontal, vertical;
    for (const auto& r : rules) {
        const bool row = r.y1 == r.y2;
        auto& events = row ? horizontal[y.snap(r.y1 * scale)] : vertical[x.snap(r.x1 * scale)];
        int a = row ? x.snap(r.x1 * scale) : y.snap(r.y1 * scale);
        int b = row ? x.snap(r.x2 * scale) : y.snap(r.y2 * scale);
        if (a == b) continue;
        if (a > b) std::swap(a, b);
        ++events[a].strokes;
        --events[b].strokes;
        const bool face = r.origin == Origin::CellEdge;
        events[a].faces += face;
        events[b].faces -= face;
    }
    auto rows = spans(horizontal), columns = spans(vertical);
    split_crossings(rows, columns);
    std::map<Point, Vertex> graph;
    const cv::Rect page({}, gray.size());
    enum class Track { Row, Column };
    const auto connect = [&](const Span& span, Track track) {
        constexpr int max_dark_ink_shade = 200;
        const bool row = track == Track::Row;
        const cv::Point normal = row ? cv::Point(0, tolerance) : cv::Point(tolerance, 0);
        const auto point = [&](int p) { return row ? Point{p, span.axis} : Point{span.axis, p}; };
        int a = span.start;
        for (int b : span.cuts) {
            if (a == b) continue;
            const auto from = point(a), to = point(b);
            auto& u = graph[from];
            auto& v = graph[to];
            u.neighbors.push_back(to);
            v.neighbors.push_back(from);
            u.horizontal += row;
            v.horizontal += row;
            u.length += b - a;
            if (!span.faces) u.open += b - a;
            if (span.faces == 2) ++u.shared;
            for (int p = a; p < b; ++p) {
                // Count each longitudinal position once, regardless of stroke thickness.
                for (int k = std::max(0, span.axis - tolerance);
                     k <= std::min((row ? mask.rows : mask.cols) - 1, span.axis + tolerance); ++k) {
                    const cv::Point q = row ? cv::Point(p, k) : cv::Point(k, p);
                    if (!mask.at<uchar>(q)) continue;
                    const int ink = gray.at<uchar>(q);
                    // As in geometry_window, allow pale ink darker than both flanks.
                    if (ink <= max_dark_ink_shade ||
                        (page.contains(q - normal) && page.contains(q + normal) &&
                         ink + binarization::rule_contrast <=
                             std::min(gray.at<uchar>(q - normal), gray.at<uchar>(q + normal)))) {
                        ++u.supported;
                        break;
                    }
                }
            }
            a = b;
        }
    };
    for (const auto& s : rows) connect(s, Track::Row);
    for (const auto& s : columns) connect(s, Track::Column);
    const auto origin = [&](const GridCell& cell) {
        return Point{x.snap(cell.bounds.x * scale), y.snap(cell.bounds.y * scale)};
    };
    for (const auto& group : grid)
        for (const auto& cell : group) ++graph[origin(cell)].cells;

    // Components can include loose strokes or several contour groups. Only trace
    // the vertices that actually anchor cells, and never infer identity by order.
    std::map<Point, size_t> component;
    std::vector<Structure> result;
    for (auto& [root, first] : graph) {
        if (first.visited) continue;
        Structure s;
        std::map<int, int> x_count, y_count;
        size_t length = 0, open = 0, supported = 0;
        int left = mask.cols, right = 0, top = mask.rows, bottom = 0;
        std::vector<Point> stack{root};
        while (!stack.empty()) {
            const auto p = stack.back();
            stack.pop_back();
            auto& v = graph.at(p);
            if (v.visited) continue;
            v.visited = true;
            stack.insert(stack.end(), v.neighbors.begin(), v.neighbors.end());
            if (groups && v.cells && !v.neighbors.empty()) component.emplace(p, result.size());
            s.cells += v.cells;
            s.shared += v.shared;
            length += v.length;
            open += v.open;
            supported += v.supported;
            left = std::min(left, p.first);
            right = std::max(right, p.first);
            top = std::min(top, p.second);
            bottom = std::max(bottom, p.second);
            const auto degree = v.neighbors.size();
            if (degree == 1) ++s.ends;
            if (!v.horizontal || v.horizontal == static_cast<int>(degree)) continue;
            if (degree == 2) ++s.corners;
            if (degree == 3) ++s.tees;
            if (degree == 4) ++s.crosses;
            if (++x_count[p.first] == 2) ++s.repeated_x;
            if (++y_count[p.second] == 2) ++s.repeated_y;
            if (x_count[p.first] == 3) ++s.aligned_columns;
            if (y_count[p.second] == 3) ++s.aligned_rows;
        }
        if (!length) continue;
        s.margin = std::min({left, top, mask.cols - 1 - right, mask.rows - 1 - bottom}) / scale;
        s.open_fraction = double(open) / length;
        s.support = double(supported) / length;
        const bool frame =
            std::max({left, top, mask.cols - 1 - right, mask.rows - 1 - bottom}) <= tolerance;
        if (s.shared && (s.tees || s.crosses) && (s.aligned_rows || s.aligned_columns) &&
            supported > length - supported && open < length - open)
            s.confidence = Confidence::strong;
        else if (s.cells && !frame)
            s.confidence = Confidence::ambiguous;
        result.push_back(s);
    }
    if (groups) {
        groups->assign(grid.size(), std::nullopt);
        for (size_t i = 0; i < grid.size(); ++i) {
            const auto& group = grid[i];
            if (group.empty()) continue;
            const auto it = component.find(origin(group.front()));
            if (it == component.end()) continue;
            if (std::all_of(group.begin(), group.end(), [&](const auto& cell) {
                    const auto found = component.find(origin(cell));
                    return found != component.end() && found->second == it->second;
                }))
                (*groups)[i] = result[it->second].confidence;
        }
    }
    return result;
}
} // namespace parsing::tables_to_json
