#include "io/files.h"
#include "tables/pdf_extract_tables_from_text_layer.h"

namespace parsing::tables_to_json {

std::vector<TextLine> make_lines(std::vector<Word> words) {
    std::sort(words.begin(), words.end(),
              [](const Word& a, const Word& b) { return (a.top + a.bottom) < (b.top + b.bottom); });
    std::vector<TextLine> lines;
    for (auto& word : words) {
        const double center = (word.top + word.bottom) / 2;
        const double height = word.bottom - word.top;
        if (lines.empty() ||
            center - lines.back().center > 0.45 * std::min(height, lines.back().height)) {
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
        if (depth % 2 == 1 && b.width * scale >= 3 && b.height * scale >= 3 &&
            std::abs(cv::contourArea(contours[i])) >= 0.85 * b.area())
            holes.push_back(b);
    }
    for (const auto& a : holes)
        for (const auto& b : holes) {
            const int left = a.x + a.width - 1, right = b.x;
            if (left - tolerance < 0 || right + tolerance >= mask.cols || right < left - 2 ||
                right - left > tolerance || std::abs(a.y - b.y) > 2 ||
                std::abs(a.br().y - b.br().y) > 2)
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
                if (run(a.x, y, -1, 0) < 2 * width || run(b.br().x - 1, y, 1, 0) < 2 * width)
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
            if (run(sample_x, b.y, 0, -1) < divider + 2 ||
                run(sample_x, b.br().y - 1, 0, 1) < divider + 2)
                continue;
            // Erase only the interior separator, leaving both horizontal rules and
            // the dangling ends intact. Subsequent slit smoothing handles the ends.
            for (int y = top + tolerance; y < bottom - tolerance; ++y)
                mask(cv::Rect(left - tolerance, y, right - left + 2 * tolerance + 1, 1)).setTo(0);
        }
}

// Recover a scanned rule's short, fragmented tail at a T junction. Long-run
// detection omits the tiny ink islands after a scan break. Extend only toward
// an existing perpendicular rule, with source ink supporting the entire tail
// apart from sub-point gaps. Do not close the mask or infer rules from text.
void restore_rule_junctions(cv::Mat& mask, const cv::Mat& image,
                            const line_detection::Result& detected, double scale) {
    cv::Mat gray;
    cv::cvtColor(image, gray, cv::COLOR_BGR2GRAY);
    const int gap_limit = static_cast<int>(std::floor(0.5 / scale));
    const int missing_limit = static_cast<int>(std::floor(grid_tolerance / scale));
    const int reach = static_cast<int>(std::floor(6 / scale));
    if (gap_limit < 1) return;
    const cv::Rect frame(0, 0, mask.cols, mask.rows);
    const cv::Mat original = mask.clone();
    for (const auto& segment : detected.segments) {
        if (segment.angle != 0) continue;
        const cv::Point along = segment.horizontal ? cv::Point(1, 0) : cv::Point(0, 1);
        const cv::Point across(-along.y, along.x);
        for (int end : {0, 2}) {
            const auto& e = segment.endpoints;
            const cv::Point start(cvRound(e[end]), cvRound(e[end + 1]));
            const cv::Point direction = along * (end == 0 ? -1 : 1);
            int gap = 0, missing = 0;
            for (int distance = 1; distance <= reach; ++distance) {
                const cv::Point p = start + direction * distance;
                if (!frame.contains(p)) break;
                if (gray.at<uchar>(p) >= 200) {
                    ++gap;
                    ++missing;
                } else
                    gap = 0;
                if (gap > gap_limit || missing > missing_limit) break;
                // A genuine crossing rule must continue on both sides, not
                // merely be another fragment of the same horizontal stroke.
                bool crossing = true;
                for (int sign : {-1, 1})
                    for (int d = 1; d <= 2 * missing_limit; ++d) {
                        const cv::Point q = p + across * (sign * d);
                        if (!frame.contains(q) || !original.at<uchar>(q)) crossing = false;
                    }
                if (!crossing) continue;
                cv::line(mask, start, p, cv::Scalar(255), 1);
                break;
            }
        }
    }
}

// Closed holes in the explicitly rasterized line geometry are actual cells, including
// rectangular spans. The enclosing contour groups connected ruled tables.
// Never fall back to whitespace-derived rows when rules are missing/broken.
std::vector<Table> extract_tables(const std::vector<Word>& words, const cv::Mat& image, double dpi,
                                  ExtractionStats* stats) {
    const auto detected = line_detection::detect(image, {0.02, true});
    cv::Mat mask = line_detection::rasterize(detected, image.size());
    restore_rule_junctions(mask, image, detected, 72.0 / dpi);
    remove_crossing_scratches(mask, 72.0 / dpi);
    std::vector<std::vector<cv::Point>> contours;
    std::vector<cv::Vec4i> hierarchy;
    cv::findContours(mask, contours, hierarchy, cv::RETR_TREE, cv::CHAIN_APPROX_SIMPLE);
    std::vector<std::vector<GridCell>> groups(contours.size());
    const double scale = 72.0 / dpi;
    for (size_t i = 0; i < contours.size(); ++i) {
        int depth = 0;
        for (int p = hierarchy[i][3]; p >= 0; p = hierarchy[p][3]) ++depth;
        if (depth % 2 == 0) continue;
        const auto bounds = cv::boundingRect(contours[i]);
        // Reject rule-thickness artifacts and nonrectangular/open cell regions.
        if (bounds.width * scale < 3 || bounds.height * scale < 3 ||
            std::abs(cv::contourArea(contours[i])) < 0.85 * bounds.area())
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
        const double epsilon = 0.015 * cv::arcLength(outline, true);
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
            const int limit = static_cast<int>(6 / scale);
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
             {}});
    }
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
    std::vector<std::pair<cv::Point2d, Table>> ordered;
    for (auto& group : groups) {
        if (group.empty()) continue;
        std::vector<double> xs, ys;
        for (const auto& cell : group) {
            xs.insert(xs.end(), {cell.bounds.x, cell.bounds.x + cell.bounds.width});
            ys.insert(ys.end(), {cell.bounds.y, cell.bounds.y + cell.bounds.height});
        }
        xs = grid_edges(std::move(xs));
        ys = grid_edges(std::move(ys));
        if (xs.size() < 2 || ys.size() < 2) continue;
        std::vector<std::vector<GridCell*>> rows(ys.size() - 1);
        const auto nearest = [](const std::vector<double>& edges, double value) {
            return std::min_element(edges.begin(), edges.end(),
                                    [value](double a, double b) {
                                        return std::abs(a - value) < std::abs(b - value);
                                    }) -
                   edges.begin();
        };
        for (auto& cell : group) {
            const size_t row = nearest(ys, cell.bounds.y);
            if (row < rows.size()) rows[row].push_back(&cell);
        }
        Table table;
        for (auto& cells : rows) {
            if (cells.empty()) continue;
            std::sort(cells.begin(), cells.end(), [](const GridCell* a, const GridCell* b) {
                return a->bounds.x < b->bounds.x;
            });
            std::vector<std::string> row;
            for (auto* cell : cells) row.push_back(cell_text(std::move(cell->words)));
            table.push_back(std::move(row));
        }
        ordered.push_back({{xs.front(), ys.front()}, std::move(table)});
    }
    std::sort(ordered.begin(), ordered.end(), [](const auto& a, const auto& b) {
        return a.first.y == b.first.y ? a.first.x < b.first.x : a.first.y < b.first.y;
    });
    std::vector<Table> tables;
    for (auto& entry : ordered) tables.push_back(std::move(entry.second));
    return tables;
}

std::vector<Table> extract_page(poppler::page& page, ExtractionStats* stats, bool* has_text) {
    poppler::page_renderer renderer;
    renderer.set_image_format(poppler::image::format_bgr24);
    renderer.set_render_hint(poppler::page_renderer::antialiasing, true);
    renderer.set_render_hint(poppler::page_renderer::text_antialiasing, true);
    auto rendered = renderer.render_page(&page, render_dpi, render_dpi);
    if (!rendered.is_valid() || rendered.format() != poppler::image::format_bgr24)
        throw std::runtime_error("Cannot render PDF page.");
    cv::Mat image(rendered.height(), rendered.width(), CV_8UC3, rendered.data(),
                  rendered.bytes_per_row());
    std::vector<Word> words;
    for (const auto& box : page.text_list()) {
        const auto rect = box.bbox();
        const auto bytes = box.text().to_utf8();
        std::string text(bytes.begin(), bytes.end());
        if (text.empty() || text.find_first_not_of(" \t\r\n") == std::string::npos) continue;
        if (!std::isfinite(rect.left()) || !std::isfinite(rect.top()) ||
            !std::isfinite(rect.right()) || !std::isfinite(rect.bottom()) || rect.width() <= 0 ||
            rect.height() <= 0)
            continue;
        words.push_back({rect.left(), rect.top(), rect.right(), rect.bottom(), std::move(text)});
    }
    if (has_text) *has_text = !words.empty();
    return extract_tables(words, image, render_dpi, stats);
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
    if (input.is_absolute() || !fs::is_regular_file(input)) {
        throw std::runtime_error("Pass a relative path to an existing PDF file.");
    }
    std::unique_ptr<poppler::document> document(poppler::document::load_from_file(input.string()));
    if (!document || document->is_locked() || document->pages() == 0) {
        throw std::runtime_error("Cannot open PDF: invalid, empty, or password protected.");
    }
    fs::path name = input.filename();
    name.replace_extension(".json");
    const fs::path output = fs::path("output/json_docs") / name;
    fs::create_directories(output.parent_path());
    if (fs::exists(output)) {
        throw std::runtime_error("Output already exists; move or remove it first: " +
                                 output.string());
    }
    io::Temporary temporary_owner(output.string() + ".tmp.XXXXXX", false,
                                  "Cannot create temporary JSON file.");
    const fs::path& temporary = temporary_owner.path();
    try {
        std::ofstream out;
        out.exceptions(std::ios::failbit | std::ios::badbit);
        out.open(temporary, std::ios::binary);
        out << "[\n";
        bool first = true;
        for (int index = 0; index < document->pages(); ++index) {
            std::unique_ptr<poppler::page> page(document->create_page(index));
            if (!page) throw std::runtime_error("Cannot load page " + std::to_string(index + 1));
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
        fs::remove(temporary);
    } catch (...) {
        std::error_code ignored;
        fs::remove(temporary, ignored);
        throw;
    }
    std::cout << "Saved: " << output.string() << '\n';
}

} // namespace parsing::tables_to_json
