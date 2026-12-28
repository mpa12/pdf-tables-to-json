#include "tables/pdf_extract_tables_from_text_layer.h"
#include "tables/table_rotation.h"
#include "pdf/coordinates.h"
#include "pdf/render.h"
#include "io/files.h"
#include <opencv2/imgproc.hpp>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <map>
#include <stdexcept>
#include <tuple>
#include <utility>

namespace parsing::tables_to_json {

std::vector<TextLine> make_lines(std::vector<Word> words) {
    constexpr double line_separation_ratio = 0.45;
    std::sort(words.begin(), words.end(),
              [](const Word& a, const Word& b) { return (a.top + a.bottom) < (b.top + b.bottom); });
    std::vector<TextLine> lines;
    for (auto& word : words) {
        const double center = (word.top + word.bottom) / 2;
        const double height = word.bottom - word.top;
        // A thin leading minus can sit just off the center of the digit box.
        const auto signed_number = [](const Word& sign, const Word& digits) {
            constexpr double max_sign_height_ratio = 0.5;
            // Compare sums of edges (twice the vertical centers) without rounding.
            constexpr double max_doubled_offset_ratio = 0.6;
            const double h = digits.bottom - digits.top;
            const double gap = digits.left - sign.right;
            return (sign.text == "-" || sign.text == "−") && gap >= 0 && gap < h &&
                   sign.bottom - sign.top < max_sign_height_ratio * h &&
                   digits.text.find_first_of("0123456789") == 0 &&
                   std::abs(sign.top + sign.bottom - digits.top - digits.bottom) <=
                       max_doubled_offset_ratio * h;
        };
        const bool beside_sign = !lines.empty() && lines.back().words.size() == 1 &&
                                 (signed_number(word, lines.back().words.front()) ||
                                  signed_number(lines.back().words.front(), word));
        if (lines.empty() ||
            (!beside_sign && center - lines.back().center >
                                 line_separation_ratio * std::min(height, lines.back().height))) {
            lines.push_back({center, height, {}});
        }
        auto& line = lines.back();
        line.center = (line.center * line.words.size() + center) / (line.words.size() + 1);
        line.height = std::max(line.height, height);
        line.words.push_back(std::move(word));
    }
    for (auto& line : lines) {
        std::sort(line.words.begin(), line.words.end(),
                  [](const Word& a, const Word& b) { return a.left < b.left; });
    }
    return lines;
}

namespace {
constexpr int min_cell_points = 3;
constexpr double min_cell_fill_ratio = 0.85;

enum class Axis { X, Y };
struct Boundary {
    double position, limit;
    size_t* index;
};

// Bounding boxes of neighboring contours can overlap at a tilted or thick rule.
// Trim only the logical end, never the physical box used by OCR and export.
void index_axis(std::vector<Boundary>& edges, const std::vector<GridCell>& group, Axis axis) {
    const bool horizontal = axis == Axis::X;
    std::vector<size_t> starts;
    for (size_t i = 0; i < edges.size(); i += 2) starts.push_back(i);
    const auto by_position = [&](size_t i, size_t j) {
        return edges[i].position < edges[j].position;
    };
    std::sort(starts.begin(), starts.end(), by_position);
    for (size_t i = 1; i < edges.size(); i += 2) {
        const auto& a = group[i / 2].bounds;
        const double end = edges[i].position;
        auto first = std::lower_bound(starts.begin(), starts.end(), end - 2 * grid_tolerance,
                                      [&](size_t j, double p) { return edges[j].position < p; });
        for (; first != starts.end() && edges[*first].position < end; ++first) {
            const auto& b = group[*first / 2].bounds;
            const double start = edges[*first].position;
            const double overlap = end - start;
            const double width =
                horizontal ? std::min(a.width, b.width) : std::min(a.height, b.height);
            if (2 * overlap >= width) continue;
            const double shared = horizontal ? std::min(a.br().y, b.br().y) - std::max(a.y, b.y)
                                             : std::min(a.br().x, b.br().x) - std::max(a.x, b.x);
            if (shared <= grid_tolerance) continue;
            edges[i].position = edges[i - 1].limit = start;
            break;
        }
    }
    std::sort(edges.begin(), edges.end(),
              [](const Boundary& a, const Boundary& b) { return a.position < b.position; });
    // Follow gradual drift only up to the nearest opposite side. Never merge
    // both boundaries of a confirmed narrow cell, even through a chain of offsets.
    size_t index = 0;
    double stop = edges.front().limit, previous = edges.front().position;
    for (auto& edge : edges) {
        if (edge.position - previous > grid_tolerance || edge.position >= stop) {
            ++index;
            stop = edge.limit;
        }
        stop = std::min(stop, edge.limit);
        *edge.index = index;
        previous = edge.position;
    }
}
} // namespace

std::vector<double> grid_edges(std::vector<double> edges) {
    std::sort(edges.begin(), edges.end());
    std::vector<double> result;
    for (size_t i = 0; i < edges.size();) {
        size_t end = i + 1;
        double sum = edges[i];
        while (end < edges.size() && edges[end] - edges[i] <= grid_tolerance) {
            sum += edges[end++];
        }
        result.push_back(sum / (end - i));
        i = end;
    }
    return result;
}

void index_cells(std::vector<GridCell>& group) {
    if (group.empty()) return;
    for (auto& cell : group) cell.range.reset();
    std::vector<CellRange> ranges(group.size());
    std::vector<Boundary> xs, ys;
    const double inf = std::numeric_limits<double>::infinity();
    for (size_t i = 0; i < group.size(); ++i) {
        const auto& b = group[i].bounds;
        const auto end = b.br();
        if (!std::isfinite(b.x) || !std::isfinite(b.y) || !std::isfinite(end.x) ||
            !std::isfinite(end.y) || !(end.x > b.x && end.y > b.y))
            return;
        auto& r = ranges[i];
        xs.push_back({b.x, end.x, &r.column});
        xs.push_back({end.x, inf, &r.colspan});
        ys.push_back({b.y, end.y, &r.row});
        ys.push_back({end.y, inf, &r.rowspan});
    }
    index_axis(xs, group, Axis::X);
    index_axis(ys, group, Axis::Y);
    // Sweep half-open rectangles. End events precede starts at shared borders.
    // Until validation succeeds the span fields hold exclusive end indices.
    enum class Edge { End, Start };
    struct Event {
        size_t row;
        Edge edge;
        const CellRange* range;
    };
    std::vector<Event> events;
    for (const auto& r : ranges) {
        if (r.column >= r.colspan || r.row >= r.rowspan) return;
        events.push_back({r.row, Edge::Start, &r});
        events.push_back({r.rowspan, Edge::End, &r});
    }
    std::sort(events.begin(), events.end(), [](const Event& a, const Event& b) {
        return std::tie(a.row, a.edge) < std::tie(b.row, b.edge);
    });
    std::map<size_t, size_t> active;
    for (const auto& event : events) {
        const auto& r = *event.range;
        if (event.edge == Edge::End) {
            active.erase(r.column);
            continue;
        }
        auto next = active.lower_bound(r.column);
        if ((next != active.end() && next->first < r.colspan) ||
            (next != active.begin() && std::prev(next)->second > r.column))
            return;
        active.emplace_hint(next, r.column, r.colspan);
    }
    for (size_t i = 0; i < group.size(); ++i) {
        auto& r = ranges[i];
        r.rowspan -= r.row;
        r.colspan -= r.column;
        group[i].range = r;
    }
}

std::string cell_text(std::vector<Word> words) {
    std::string text;
    for (const auto& line : make_lines(std::move(words))) {
        if (!text.empty()) text += '\n';
        bool first = true;
        for (const auto& word : line.words) {
            if (!first) text += ' ';
            text += word.text;
            first = false;
        }
    }
    return text;
}

// A short scan scratch can cross both horizontal borders and split one cell.
// Repair only a locally thin divider with dangling ends in the rows above and
// below, surrounded by substantially thicker rules. Text/emptiness is not used.
void remove_crossing_scratches(cv::Mat& mask, double scale) {
    constexpr int max_edge_offset_px = 2;
    constexpr int max_hole_overlap_px = 2;
    constexpr int min_outer_width_ratio = 2;
    constexpr int min_border_excess_px = 2;
    std::vector<std::vector<cv::Point>> contours;
    std::vector<cv::Vec4i> hierarchy;
    cv::findContours(mask, contours, hierarchy, cv::RETR_TREE, cv::CHAIN_APPROX_SIMPLE);
    const int tolerance = static_cast<int>(std::floor(grid_tolerance / scale));
    if (tolerance < 2) return;
    const auto run = [&](int x, int y, int dx, int dy) {
        int width = 0;
        while (width < tolerance * 3 && x >= 0 && y >= 0 && x < mask.cols && y < mask.rows &&
               mask.at<uchar>(y, x)) {
            ++width;
            x += dx;
            y += dy;
        }
        return width;
    };
    std::vector<cv::Rect> holes;
    for (size_t i = 0; i < contours.size(); ++i) {
        if (hierarchy[i][3] < 0) continue;
        int depth = 0;
        for (int p = hierarchy[i][3]; p >= 0; p = hierarchy[p][3]) ++depth;
        const auto b = cv::boundingRect(contours[i]);
        if (depth % 2 == 1 && b.width * scale >= min_cell_points &&
            b.height * scale >= min_cell_points &&
            std::abs(cv::contourArea(contours[i])) >= min_cell_fill_ratio * b.area())
            holes.push_back(b);
    }
    for (const auto& a : holes)
        for (const auto& b : holes) {
            const int left = a.x + a.width - 1, right = b.x;
            if (left - tolerance < 0 || right + tolerance >= mask.cols ||
                right < left - max_hole_overlap_px || right - left > tolerance ||
                std::abs(a.y - b.y) > max_edge_offset_px ||
                std::abs(a.br().y - b.br().y) > max_edge_offset_px)
                continue;
            const int top = std::max(a.y, b.y), bottom = std::min(a.br().y, b.br().y) - 1;
            if (bottom - top < 4 * tolerance) continue;
            // Sample away from intersections; the separator may be slightly tilted.
            int divider = 0;
            bool thin = true;
            for (int fraction : {1, 2, 3}) {
                const int y = top + (bottom - top) * fraction / 4;
                int x = left - tolerance;
                while (x <= right + tolerance && !mask.at<uchar>(y, x)) ++x;
                const int width = run(x, y, 1, 0);
                divider = std::max(divider, width);
                if (!width || width > tolerance / 2) thin = false;
                // Opposite outer borders must be real, thicker rules too.
                if (run(a.x, y, -1, 0) < min_outer_width_ratio * width ||
                    run(b.br().x - 1, y, 1, 0) < min_outer_width_ratio * width)
                    thin = false;
            }
            if (!thin) continue;
            const int x = (left + right) / 2;
            const auto dangling = [&](int y, int direction) {
                // There must be a thin continuation past the crossing, then white
                // space before the next row border (not a table-column divider).
                bool seen = false;
                for (int distance = 2 * tolerance; distance < (bottom - top) / 2; ++distance) {
                    const int yy = y + direction * distance;
                    if (yy < 0 || yy >= mask.rows) return false;
                    int first = x - tolerance;
                    while (first <= x + tolerance && !mask.at<uchar>(yy, first)) ++first;
                    if (first > x + tolerance) return seen;
                    const int width = run(first, yy, 1, 0);
                    if (width > tolerance / 2) return false;
                    seen = true;
                }
                return false;
            };
            if (!dangling(top, -1) || !dangling(bottom, 1)) continue;
            const int sample_x = (b.x + b.br().x) / 2;
            if (run(sample_x, b.y, 0, -1) < divider + min_border_excess_px ||
                run(sample_x, b.br().y - 1, 0, 1) < divider + min_border_excess_px)
                continue;
            // Erase only the interior separator, leaving both horizontal rules and
            // the dangling ends intact. Subsequent slit smoothing handles the ends.
            for (int y = top + tolerance; y < bottom - tolerance; ++y)
                mask(cv::Rect(left - tolerance, y, right - left + 2 * tolerance + 1, 1)).setTo(0);
        }
}

// Closed holes in the explicitly rasterized line geometry are actual cells, including
// rectangular spans. The enclosing contour groups connected ruled tables.
// Never fall back to whitespace-derived rows when rules are missing/broken.
std::vector<Table> extract_tables(const std::vector<Word>& words, const cv::Mat& image, double dpi,
                                  ExtractionStats* stats) {
    constexpr double min_rule_fraction = 0.02;
    const auto detected =
        line_detection::detect(image, line_detection::Options::at_least(min_rule_fraction));
    cv::Mat mask = line_detection::rasterize(detected, image.size());
    auto groups = reconstruct_grid(image, detected, mask, dpi);
    assign_words(groups, words, stats);
    return export_grid(std::move(groups));
}

Grid reconstruct_grid(const cv::Mat& image, const line_detection::Result& detected, cv::Mat& mask,
                      double dpi) {
    const double scale = pdf::points_per_pixel(dpi);
    restore_rule_junctions(mask, image, detected, scale);
    remove_crossing_scratches(mask, scale);
    std::vector<std::vector<cv::Point>> contours;
    std::vector<cv::Vec4i> hierarchy;
    cv::findContours(mask, contours, hierarchy, cv::RETR_TREE, cv::CHAIN_APPROX_SIMPLE);
    std::vector<std::vector<GridCell>> groups(contours.size());
    for (size_t i = 0; i < contours.size(); ++i) {
        int depth = 0;
        for (int p = hierarchy[i][3]; p >= 0; p = hierarchy[p][3]) ++depth;
        if (depth % 2 == 0) continue;
        const auto bounds = cv::boundingRect(contours[i]);
        // Reject rule-thickness artifacts and nonrectangular/open cell regions.
        if (bounds.width * scale < min_cell_points || bounds.height * scale < min_cell_points ||
            std::abs(cv::contourArea(contours[i])) < min_cell_fill_ratio * bounds.area())
            continue;
        // A thin dark spur attached to a border can cut a deep, narrow slit
        // into an otherwise rectangular hole (e.g. scanned rule/print marks).
        // Close only this already-enclosed hole's silhouette, never the rule
        // mask: this cannot create cells across missing/open borders. Limit
        // repairs to the existing 2-point geometry tolerance, so broad notches
        // and nonrectangular spans still fail the rectangle checks below.
        const int radius = static_cast<int>(std::floor(grid_tolerance / scale / 2));
        std::vector<cv::Point> outline = contours[i];
        if (radius > 0) {
            const int padding = radius + 1;
            cv::Mat silhouette =
                cv::Mat::zeros(bounds.height + 2 * padding, bounds.width + 2 * padding, CV_8UC1);
            const cv::Point offset = cv::Point(padding, padding) - bounds.tl();
            cv::drawContours(silhouette, contours, static_cast<int>(i), cv::Scalar(255), cv::FILLED,
                             cv::LINE_8, cv::noArray(), 0, offset);
            cv::morphologyEx(
                silhouette, silhouette, cv::MORPH_CLOSE,
                cv::getStructuringElement(cv::MORPH_RECT, {2 * radius + 1, 2 * radius + 1}));
            std::vector<std::vector<cv::Point>> repaired;
            cv::findContours(silhouette, repaired, cv::RETR_EXTERNAL, cv::CHAIN_APPROX_SIMPLE);
            if (repaired.size() != 1) continue;
            outline = std::move(repaired.front());
            for (auto& point : outline) point -= offset;
        }
        std::vector<cv::Point> corners;
        constexpr double perimeter_tolerance_ratio = 0.015;
        const double epsilon = perimeter_tolerance_ratio * cv::arcLength(outline, true);
        cv::approxPolyDP(outline, corners, epsilon, true);
        if (corners.size() != 4 || !cv::isContourConvex(corners)) continue;
        const auto aligned = [&]() {
            for (size_t c = 0; c < corners.size(); ++c) {
                const auto delta = corners[c] - corners[(c + 1) % corners.size()];
                if (std::min(std::abs(delta.x), std::abs(delta.y)) * scale > grid_tolerance)
                    return false;
            }
            return true;
        };
        if (!aligned()) {
            // Perimeter-scaled simplification can displace a shallow cell's
            // corner onto a one-pixel side bump, making its border diagonal.
            // Retry with finer precision, not a looser alignment threshold.
            // Keep the original result for cells already passing validation.
            if (epsilon <= grid_tolerance / scale) continue;
            cv::approxPolyDP(outline, corners, grid_tolerance / scale, true);
            if (corners.size() != 4 || !cv::isContourConvex(corners) || !aligned()) continue;
        }
        // Use the center of each border, not the inner edge: opposite sides
        // of a thick rule must map to the same grid coordinate.
        const auto border_center = [&](int x, int y, int dx, int dy) {
            int steps = 0;
            constexpr int max_border_depth_points = 6;
            const int limit = static_cast<int>(max_border_depth_points / scale);
            while (steps < limit && x + dx >= 0 && y + dy >= 0 && x + dx < mask.cols &&
                   y + dy < mask.rows && mask.at<uchar>(y + dy, x + dx)) {
                x += dx;
                y += dy;
                ++steps;
            }
            return steps / 2.0;
        };
        const int right = bounds.x + bounds.width - 1, bottom = bounds.y + bounds.height - 1;
        const int mid_x = (bounds.x + right) / 2, mid_y = (bounds.y + bottom) / 2;
        const double left_edge = bounds.x - border_center(bounds.x, mid_y, -1, 0);
        const double right_edge = right + border_center(right, mid_y, 1, 0);
        const double top_edge = bounds.y - border_center(mid_x, bounds.y, 0, -1);
        const double bottom_edge = bottom + border_center(mid_x, bottom, 0, 1);
        groups[hierarchy[i][3]].push_back(
            {{left_edge * scale, top_edge * scale, (right_edge - left_edge) * scale,
              (bottom_edge - top_edge) * scale},
             bounds,
             {}});
    }
    for (auto& group : groups) index_cells(group);
    return groups;
}

void assign_words(Grid& groups, const std::vector<Word>& words, ExtractionStats* stats) {
    // Assign each box once, by greatest overlap with a detected cell. This also
    // tolerates OCR boxes that extend slightly across a rule; no text is split.
    size_t assigned = 0;
    for (const auto& word : words) {
        GridCell* best = nullptr;
        double overlap = 0;
        const cv::Rect2d box(word.left, word.top, word.right - word.left, word.bottom - word.top);
        for (auto& group : groups)
            for (auto& cell : group) {
                const double area = (box & cell.bounds).area();
                if (area > overlap) {
                    overlap = area;
                    best = &cell;
                }
            }
        if (best) {
            best->words.push_back(word);
            ++assigned;
        }
    }
    if (stats) stats->omitted_words = words.size() - assigned;
}

namespace {
struct GroupEdges {
    std::vector<double> xs, ys;
};

GroupEdges group_edges(const std::vector<GridCell>& group) {
    std::vector<double> xs, ys;
    for (const auto& cell : group) {
        xs.insert(xs.end(), {cell.bounds.x, cell.bounds.x + cell.bounds.width});
        ys.insert(ys.end(), {cell.bounds.y, cell.bounds.y + cell.bounds.height});
    }
    return {grid_edges(std::move(xs)), grid_edges(std::move(ys))};
}

std::vector<Table> export_grid_impl(Grid& groups, ExportMap* mapping,
                                    const std::vector<TableFrame*>& frames = {}) {
    struct Entry {
        cv::Point2d origin;
        Table table;
        size_t index;
    };
    std::vector<Entry> ordered;
    ExportMap layouts;
    for (size_t g = 0; g < groups.size(); ++g) {
        if (groups[g].empty()) continue;
        auto* frame = frames.empty() ? nullptr : frames[g];
        auto& group = frame ? frame->cells : groups[g];
        auto axes = group_edges(groups[g]);
        // Match standalone page order, including averaging of near-coincident borders.
        const cv::Point2d origin(axes.xs.front(), axes.ys.front());
        if (frame) axes = group_edges(group);
        if (axes.xs.size() < 2 || axes.ys.size() < 2) continue;
        std::vector<std::vector<size_t>> rows(axes.ys.size() - 1);
        const auto nearest = [](const std::vector<double>& edges, double value) {
            return std::min_element(edges.begin(), edges.end(),
                                    [value](double a, double b) {
                                        return std::abs(a - value) < std::abs(b - value);
                                    }) -
                   edges.begin();
        };
        for (size_t i = 0; i < group.size(); ++i) {
            const size_t row = nearest(axes.ys, group[i].bounds.y);
            if (row < rows.size()) rows[row].push_back(i);
        }
        Table table;
        if (mapping) layouts.push_back({g, {}});
        for (auto& cells : rows) {
            if (cells.empty()) continue;
            std::sort(cells.begin(), cells.end(),
                      [&](size_t a, size_t b) { return group[a].bounds.x < group[b].bounds.x; });
            if (mapping) layouts.back().rows.emplace_back();
            auto& row = table.emplace_back();
            for (size_t i : cells) {
                if (mapping) layouts.back().rows.back().push_back(&groups[g][i]);
                row.push_back(cell_text(std::move(group[i].words)));
            }
        }
        ordered.push_back({origin, std::move(table), ordered.size()});
    }
    std::sort(ordered.begin(), ordered.end(), [](const auto& a, const auto& b) {
        return std::tie(a.origin.y, a.origin.x) < std::tie(b.origin.y, b.origin.x);
    });
    std::vector<Table> tables;
    for (auto& entry : ordered) {
        if (mapping) mapping->push_back(std::move(layouts[entry.index]));
        tables.push_back(std::move(entry.table));
    }
    return tables;
}
} // namespace

std::vector<Table> export_grid(Grid groups) {
    return export_grid_impl(groups, nullptr);
}

std::vector<Table> export_grid(Grid& groups, ExportMap& mapping) {
    mapping.clear();
    return export_grid_impl(groups, &mapping);
}

std::vector<Table> export_with_frames(Grid& source, std::vector<TableFrame>& frames,
                                      ExportMap* mapping) {
    std::vector<TableFrame*> by_group(source.size());
    for (auto& frame : frames) {
        if (frame.group >= source.size() || by_group[frame.group] ||
            frame.cells.size() != source[frame.group].size())
            throw std::invalid_argument("Table frame does not match the source grid");
        by_group[frame.group] = &frame;
    }
    if (mapping) mapping->clear();
    return export_grid_impl(source, mapping, by_group);
}

std::vector<Table> extract_page(poppler::page& page, ExtractionStats* stats, bool* has_text) {
    const pdf::Renderer renderer;
    auto rendered = renderer.render(page, render_dpi, "Cannot render PDF page.");
    const auto image = pdf::pixel_view(rendered);
    const auto words = page_words(page);
    if (has_text) *has_text = !words.empty();
    return extract_tables(words, image, render_dpi, stats);
}

bool keep_page_word(const Word& word, WordFilterCounts* dropped) {
    if (word.text.find_first_not_of(" \t\r\n") == std::string::npos) {
        if (dropped) ++dropped->blank;
        return false;
    }
    if (!std::isfinite(word.left) || !std::isfinite(word.top) || !std::isfinite(word.right) ||
        !std::isfinite(word.bottom) || word.right <= word.left || word.bottom <= word.top) {
        if (dropped) ++dropped->invalid_boxes;
        return false;
    }
    return true;
}

namespace {
std::optional<image::QuarterTurn> native_correction(const poppler::text_box& box) {
    // Poppler counts clockwise quarter turns in the rendered frame (including /Rotate).
    // Vertical writing mode changes line direction without necessarily turning glyphs.
    if (!box.has_font_info() || box.get_wmode() != poppler::text_box::horizontal_wmode)
        return std::nullopt;
    const int turns = box.rotation();
    if (turns < 0 || turns > 3) return std::nullopt;
    return image::inverse(static_cast<image::QuarterTurn>(90 * turns));
}
} // namespace

std::vector<Word> page_words(poppler::page& page, WordFilterCounts* dropped) {
    std::vector<Word> words;
    for (const auto& box : page.text_list(poppler::page::text_list_include_font)) {
        const auto rect = box.bbox();
        const auto bytes = box.text().to_utf8();
        Word word{rect.left(), rect.top(), rect.right(), rect.bottom(),
                  std::string(bytes.begin(), bytes.end())};
        if (!keep_page_word(word, dropped)) continue;
        word.native_correction = native_correction(box);
        words.push_back(std::move(word));
    }
    return words;
}

std::string json_string(const std::string& value) {
    constexpr char hex[] = "0123456789abcdef";
    std::string result = "\"";
    for (unsigned char c : value) {
        if (c == '"' || c == '\\') {
            result += '\\';
            result += static_cast<char>(c);
        } else if (c < 0x20) {
            result += "\\u00";
            result += hex[c >> 4];
            result += hex[c & 15];
        } else {
            result += static_cast<char>(c);
        }
    }
    return result + '"';
}

void write_table(std::ostream& out, int page, const Table& table) {
    out << "  {\"page\": " << page << ", \"table\": [\n";
    for (size_t r = 0; r < table.size(); ++r) {
        out << "    [";
        for (size_t c = 0; c < table[r].size(); ++c) {
            if (c) out << ", ";
            out << json_string(table[r][c]);
        }
        out << ']' << (r + 1 < table.size() ? ",\n" : "\n");
    }
    out << "  ]}";
}

void process_pdf(const fs::path& input) {
    io::require_relative_pdf(input);
    const auto document = pdf::open_document(input);
    fs::path name = input.filename();
    name.replace_extension(".json");
    const fs::path output = fs::path("output/json_docs") / name;
    io::prepare_output(output);
    const auto temporary_owner =
        io::Temporary::file(output.string() + ".tmp.XXXXXX", "Cannot create temporary JSON file.");
    const fs::path& temporary = temporary_owner.path();
    std::ofstream out;
    out.exceptions(std::ios::failbit | std::ios::badbit);
    out.open(temporary, std::ios::binary);
    out << "[\n";
    bool first = true;
    for (int index = 0; index < document->pages(); ++index) {
        const auto page = pdf::load_page(*document, index);
        ExtractionStats stats;
        bool has_text;
        const auto tables = extract_page(*page, &stats, &has_text);
        if (!has_text)
            std::cerr << "Warning: page has no usable text; ruled cells will be empty.\n";
        if (stats.omitted_words)
            std::cerr << "Warning: " << stats.omitted_words
                      << " text box(es) outside detected closed cells were omitted.\n";
        std::cout << "Page " << index + 1 << '/' << document->pages() << ": " << tables.size()
                  << " table(s)\n";
        if (tables.empty())
            std::cerr << "Warning: page " << index + 1
                      << " has no detected closed ruled cells; no whitespace fallback.\n";
        for (const auto& table : tables) {
            if (!first) out << ",\n";
            write_table(out, index + 1, table);
            first = false;
        }
    }
    out << "\n]\n";
    out.close();
    io::publish(temporary, output);
    std::cout << "Saved: " << output.string() << '\n';
}

} // namespace parsing::tables_to_json
