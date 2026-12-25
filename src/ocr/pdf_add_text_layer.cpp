#include "pdf/render.h"
#include "ocr/column_profile.h"
#include "io/subprocess.h"
#include "io/files.h"
#include "ocr/pdf_add_text_layer.h"
#include <tesseract/resultiterator.h>

namespace parsing::text_layer_pdf {

void run_qpdf(const std::vector<std::string>& arguments) {
    const int status = io::run_process("qpdf", arguments, true, "Cannot start qpdf.",
                                       "Cannot assemble text layer (qpdf failed).");
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0)
        throw std::runtime_error("Cannot assemble text layer (qpdf failed).");
}

// Each qpdf overlay wraps its inputs in Form XObjects. A left-fold creates
// O(regions) nesting and readers eventually stop descending into older layers.
// A balanced merge keeps nesting logarithmic, including on dense tables.
fs::path merge_regions(const fs::path& regions, size_t count, const fs::path& directory,
                       const std::string& prefix) {
    if (count == 0) throw std::runtime_error("No region pages to merge.");
    std::vector<fs::path> level;
    size_t serial = 0;
    const auto next_path = [&]() {
        return directory / (prefix + "-" + std::to_string(serial++) + ".pdf");
    };
    for (size_t i = 0; i < count; ++i) {
        const auto path = next_path();
        run_qpdf(
            {"--empty", "--pages", regions.string(), std::to_string(i + 1), "--", path.string()});
        level.push_back(path);
    }
    while (level.size() > 1) {
        std::vector<fs::path> next;
        for (size_t i = 0; i < level.size(); i += 2) {
            if (i + 1 == level.size()) {
                next.push_back(level[i]);
                continue;
            }
            const auto path = next_path();
            run_qpdf({level[i].string(), "--overlay", level[i + 1].string(), "--", path.string()});
            fs::remove(level[i]);
            fs::remove(level[i + 1]);
            next.push_back(path);
        }
        level = std::move(next);
    }
    return level.front();
}

std::vector<cv::Rect> find_cells(const cv::Mat& mask) {
    std::vector<std::vector<cv::Point>> contours;
    std::vector<cv::Vec4i> hierarchy;
    cv::findContours(mask, contours, hierarchy, cv::RETR_TREE, cv::CHAIN_APPROX_SIMPLE);
    std::vector<cv::Rect> cells;
    for (size_t i = 0; i < contours.size(); ++i) {
        int depth = 0;
        for (int p = hierarchy[i][3]; p >= 0; p = hierarchy[p][3]) ++depth;
        if (depth % 2 == 0) continue;
        const auto bounds = cv::boundingRect(contours[i]);
        // Only closed, approximately rectangular holes are cells. Missing dividers
        // naturally produce merged cells; do not invent boundaries from whitespace.
        if (bounds.width < 12 || bounds.height < 12 ||
            std::abs(cv::contourArea(contours[i])) < 0.85 * bounds.area())
            continue;
        std::vector<cv::Point> corners;
        cv::approxPolyDP(contours[i], corners, 0.015 * cv::arcLength(contours[i], true), true);
        if (corners.size() != 4 || !cv::isContourConvex(corners)) continue;
        bool aligned = true;
        for (size_t c = 0; c < corners.size(); ++c) {
            const auto delta = corners[c] - corners[(c + 1) % corners.size()];
            if (std::min(std::abs(delta.x), std::abs(delta.y)) > 8) aligned = false;
        }
        if (!aligned) continue;
        bool overlaps = false;
        for (const auto& cell : cells)
            if ((cell & bounds).area() > 0) overlaps = true;
        if (!overlaps) cells.push_back(bounds);
    }
    std::sort(cells.begin(), cells.end(), [](const cv::Rect& a, const cv::Rect& b) {
        return a.y == b.y ? a.x < b.x : a.y < b.y;
    });
    return cells;
}

namespace {
// Walk parallel to one edge. The contour bounds include the innermost rule pixel.
// A junction or a touching letter can widen one profile, but not its neighbours.
void trace_edge(const cv::Mat& gray, const cv::Mat& geometry, cv::Mat& erase, cv::Point start,
                cv::Point step, cv::Point inward, int length, int image_dpi, double slope = 0) {
    const int unit = std::clamp(cvRound(image_dpi / 300.0), 1, 16);
    const int limit = 8 * unit;
    const cv::Rect page({}, gray.size());
    std::vector<int> widths(length);
    const auto origin = [&](int i) { return start + step * i + inward * cvRound(i * slope); };
    for (int i = 0; i < length; ++i) {
        const auto base = origin(i);
        const auto rule = [&](int d) {
            const auto p = base + inward * d;
            return page.contains(p) && geometry.at<uchar>(p);
        };
        if (!rule(0)) continue;
        int edge = 0, outer = 0;
        while (outer > -limit && rule(outer - 1)) --outer;
        while (edge < limit && rule(edge + 1)) ++edge;
        for (int d = outer; d <= 0; ++d) erase.at<uchar>(base + inward * d) = 255;
        const int thickness = edge - outer + 1;
        const int margin = std::min(limit, 2 * unit + thickness / 2);
        int end = edge;
        int lightest = 0;
        for (int d = edge + 1; d <= edge + margin; ++d) {
            const auto p = base + inward * d;
            if (!page.contains(p) || gray.at<uchar>(p) >= 245) break;
            // A second dark stroke beyond a light valley is not a fringe.
            const int shade = gray.at<uchar>(p);
            if (lightest >= 180 && shade < lightest - 40) break;
            lightest = std::max(lightest, shade);
            end = d;
        }
        widths[i] = end + 1;
        // Protect detached ink and short contacts in the initial fringe.
        // The second pass restores only layers supported along the rule.
        for (int d = edge + 1; edge < limit && d <= edge + 2 * unit; ++d) {
            const auto p = base + inward * d;
            if (page.contains(p) && gray.at<uchar>(p) < 128 && (!rule(d) || d > end))
                erase.at<uchar>(p) = 0;
        }
    }
    // Require sustained support for each extra layer. A short gap in a ragged
    // edge is harmless; a single perpendicular stroke cannot grow the mask.
    const int radius = std::min(5 * unit, length / 3);
    for (int i = 0; i < length; ++i) {
        const auto base = origin(i);
        for (int d = 1; d < widths[i]; ++d) {
            // Farther from the contour, require a longer parallel run. This
            // keeps small serifs and the ends of perpendicular marks intact.
            const int window = d <= 2 * unit ? radius : 3 * radius;
            const int first = std::max(0, i - window), last = std::min(length - 1, i + window);
            const auto p = base + inward * d;
            if (!page.contains(p) || erase.at<uchar>(p) || gray.at<uchar>(p) == 255) continue;
            const int support = std::count_if(widths.begin() + first, widths.begin() + last + 1,
                                              [d](int w) { return w > d; });
            if (support * 2 > last - first + 1 ||
                (d <= 2 * unit && gray.at<uchar>(p) >= 180 && support >= 2))
                erase.at<uchar>(p) = 255;
        }
    }
}
} // namespace

cv::Mat border_erase_mask(const cv::Mat& gray, const cv::Mat& geometry,
                          const std::vector<cv::Rect>& cells, int image_dpi) {
    const int unit = std::clamp(cvRound(image_dpi / 300.0), 1, 16);
    cv::Mat erase = cv::Mat::zeros(gray.size(), CV_8U);
    // Keep a narrow fallback at repaired junctions and contour gaps. The
    // profiles below can both retract and extend this provisional fringe.
    for (const auto& cell : cells) cv::rectangle(erase, cell, 255, 8 * unit);
    cv::bitwise_and(geometry, erase, erase);
    cv::dilate(erase, erase,
               cv::getStructuringElement(cv::MORPH_RECT, {4 * unit + 1, 4 * unit + 1}));
    for (const auto& cell : cells) {
        if (cell.empty()) continue;
        const auto last = cell.br() - cv::Point(1, 1);
        for (int sign : {1, -1}) {
            const auto start = sign > 0 ? cell.tl() : last;
            trace_edge(gray, geometry, erase, start, {sign, 0}, {0, sign}, cell.width, image_dpi);
            trace_edge(gray, geometry, erase, start, {0, sign}, {sign, 0}, cell.height, image_dpi);
        }
    }
    return erase;
}

static cv::Mat clean_page(const cv::Mat& rgb, const line_detection::Result& long_lines,
                          const cv::Mat& mask, const std::vector<cv::Rect>& cells, int image_dpi) {
    cv::Mat gray;
    cv::cvtColor(rgb, gray, cv::COLOR_RGB2GRAY);
    auto erase = border_erase_mask(gray, mask, cells, image_dpi);
    // Standalone OCR also reads the space outside cells. Follow both sides of
    // long rules there, but do not treat a long glyph inside a cell as a rule.
    const auto geometry = line_detection::rasterize(long_lines, rgb.size());
    cv::Mat outside = cv::Mat::zeros(rgb.size(), CV_8U);
    for (const auto& line : long_lines.segments) {
        const auto& e = line.endpoints;
        const int axis = line.horizontal ? 0 : 1;
        const double span = e[axis + 2] - e[axis];
        if (std::abs(span) < 1) continue;
        const int sign = span > 0 ? 1 : -1;
        const cv::Point step(line.horizontal ? sign : 0, line.horizontal ? 0 : sign);
        const cv::Point normal(line.horizontal ? 0 : 1, line.horizontal ? 1 : 0);
        const double slope = (e[3 - axis] - e[1 - axis]) / std::abs(span);
        const cv::Point start(cvRound(e[0]), cvRound(e[1]));
        // The rasterizer has square ends. Include ink in a small rounded
        // cap at each measured endpoint, without extending the whole rule.
        const int cap = std::max(1, cvRound(line.thickness / 2 + image_dpi / 150.0));
        for (const auto& point : {start, cv::Point(cvRound(e[2]), cvRound(e[3]))})
            cv::circle(outside, point, cap, 255, cv::FILLED);
        for (int side : {-1, 1})
            trace_edge(gray, geometry, outside, start, step, normal * side,
                       cvRound(std::abs(span)) + 1, image_dpi, slope * side);
    }
    for (const auto& cell : cells) outside(cell).setTo(0);
    cv::bitwise_or(erase, outside, erase);
    cv::Mat cleaned = rgb.clone();
    cleaned.setTo(cv::Scalar::all(255), erase);
    return cleaned;
}

cv::Mat clean_for_ocr(const cv::Mat& rgb, const line_detection::Result& long_lines,
                      const cv::Mat& short_mask, const std::vector<cv::Rect>& cells) {
    return clean_page(rgb, long_lines, short_mask, cells, dpi);
}

static cv::Mat prepare_page(const cv::Mat& rgb, const line_detection::Result& detected,
                            const cv::Mat& mask, const std::vector<cv::Rect>& cells,
                            int image_dpi) {
    line_detection::Result long_lines;
    for (const auto& line : detected.segments) {
        const auto& e = line.endpoints;
        const double length = line.horizontal ? std::abs(e[2] - e[0]) : std::abs(e[3] - e[1]);
        if (length + (line.angle == 0 ? 1 : 0) >= 0.10 * (line.horizontal ? rgb.cols : rgb.rows))
            long_lines.segments.push_back(line);
    }
    return clean_page(rgb, long_lines, mask, cells, image_dpi);
}

PixPtr make_pix(const cv::Mat& rgb) {
    PixPtr image(pixCreate(rgb.cols, rgb.rows, 32));
    if (!image) throw std::runtime_error("Cannot allocate OCR image.");
    pixSetResolution(image.get(), dpi, dpi);
    auto* data = pixGetData(image.get());
    const int stride = pixGetWpl(image.get());
    for (int y = 0; y < rgb.rows; ++y) {
        if (rgb.type() == CV_8UC1) {
            // Preserve the same 32-bit RGB samples without a three-channel page copy.
            const auto* row = rgb.ptr<uchar>(y);
            for (int x = 0; x < rgb.cols; ++x)
                composeRGBPixel(row[x], row[x], row[x], &data[size_t(y) * stride + x]);
            continue;
        }
        const auto* row = rgb.ptr<cv::Vec3b>(y);
        for (int x = 0; x < rgb.cols; ++x)
            composeRGBPixel(row[x][0], row[x][1], row[x][2], &data[size_t(y) * stride + x]);
    }
    return image;
}

namespace {
// Clear page state even when recognition or allocation throws; keep Init()
// and the caller's segmentation mode intact for reuse of the engine.
struct OcrStateGuard {
    tesseract::TessBaseAPI& api;
    tesseract::PageSegMode mode;
    ~OcrStateGuard() {
        api.Clear();
        api.SetPageSegMode(mode);
    }
};
} // namespace

void recognize_region(tesseract::TessBaseAPI& ocr, tesseract::TessPDFRenderer& pdf, PIX* image,
                      const cv::Rect& region, tesseract::PageSegMode mode) {
    OcrStateGuard guard{ocr, ocr.GetPageSegMode()};
    ocr.SetPageSegMode(mode);
    ocr.SetImage(image);
    ocr.SetSourceResolution(dpi);
    // Keep the full-page image: rectangle coordinates and PDF dimensions stay
    // in the original page coordinate system, including for small numeric cells.
    ocr.SetRectangle(region.x, region.y, region.width, region.height);
    if (ocr.Recognize(nullptr) != 0 || !pdf.AddImage(&ocr))
        throw std::runtime_error("Cannot recognize or save OCR region.");
}

namespace {
void set_image(tesseract::TessBaseAPI& ocr, const cv::Mat& pixels, int resolution) {
    auto image = make_pix(pixels);
    pixSetResolution(image.get(), resolution, resolution);
    ocr.SetImage(image.get());
    ocr.SetSourceResolution(resolution);
}

Candidate read_region(tesseract::TessBaseAPI& ocr, const cv::Rect& region,
                      tesseract::PageSegMode mode, Preparation preparation, cv::Point origin,
                      int zoom, bool pale) {
    ocr.SetPageSegMode(mode);
    ocr.SetRectangle(region.x, region.y, region.width, region.height);
    if (ocr.Recognize(nullptr) != 0) throw std::runtime_error("Cannot recognize OCR region.");
    Candidate result{mode, preparation, {}, {}};
    result.below_confidence = pale && ocr.MeanTextConf() < 80;
    std::unique_ptr<tesseract::ResultIterator> iterator(ocr.GetIterator());
    if (!iterator) return result;
    constexpr auto level = tesseract::RIL_WORD;
    do {
        std::unique_ptr<char[]> text(iterator->GetUTF8Text(level));
        int left, top, right, bottom;
        if (!text || !text[0] || !iterator->BoundingBox(level, &left, &top, &right, &bottom))
            continue;
        // Tesseract already includes SetRectangle's offset. Undo only the image transform.
        cv::Rect box(cv::Point(left / zoom, top / zoom),
                     cv::Point((right + zoom - 1) / zoom, (bottom + zoom - 1) / zoom));
        result.words.push_back({box + origin, text.get(), iterator->Confidence(level)});
    } while (iterator->Next(level));
    return result;
}

Candidate retry_cell(tesseract::TessBaseAPI& ocr, const cv::Mat& gray, const CellLayout& layout,
                     int resolution, bool pale, bool otsu, bool contextual) {
    const int zoom = layout.height < resolution / 18.0 ? 2 : 1;
    const int pad = std::max(2, cvRound(layout.height * (otsu ? 0.8 : 0.4)));
    // Include nearby punctuation but leave distant frame remnants outside the crop.
    const int margin = std::max(pad, layout.content.height / 3);
    const auto roi =
        (layout.content + cv::Size(2 * margin, 2 * margin) - cv::Point(margin, margin)) &
        layout.bounds;
    cv::Mat crop = gray(roi).clone();
    if (otsu) cv::threshold(crop, crop, 0, 255, cv::THRESH_BINARY | cv::THRESH_OTSU);
    cv::copyMakeBorder(crop, crop, pad, pad, pad, pad, cv::BORDER_CONSTANT, 255);
    if (zoom > 1) cv::resize(crop, crop, {}, zoom, zoom, cv::INTER_CUBIC);
    set_image(ocr, crop, resolution * zoom);
    auto mode = layout.mode;
    if (contextual) {
        // Keep both passes unrestricted: a whitelist can hide signs, units and code letters.
        mode = tesseract::PSM_SINGLE_LINE;
    } else if (!otsu) {
        if (layout.multiline)
            mode = tesseract::PSM_SPARSE_TEXT;
        else
            mode = mode == tesseract::PSM_SINGLE_LINE ? tesseract::PSM_SINGLE_BLOCK
                                                      : tesseract::PSM_SINGLE_LINE;
    }
    auto result =
        read_region(ocr, {{}, crop.size()}, mode, otsu ? Preparation::Otsu : Preparation::Gray,
                    roi.tl() - cv::Point(pad, pad), zoom, pale);
    result.source = roi;
    return result;
}

std::vector<tables_to_json::Word> recognize_regions(const cv::Mat& cleaned,
                                                    const std::vector<CellRegion>& cells,
                                                    tesseract::TessBaseAPI& ocr, int image_dpi,
                                                    const cv::Mat& outside, const cv::Mat& gray,
                                                    CellStats& stats) {
    OcrStateGuard guard{ocr, ocr.GetPageSegMode()};
    stats = {};
    std::vector<tables_to_json::Word> words;
    const double scale = 72.0 / image_dpi;
    const auto append = [&](const Candidate& result, cv::Rect cell) {
        for (const auto& word : result.words) {
            const auto box = (word.box + cell.tl()) & cell;
            if (!box.empty())
                words.push_back({box.x * scale, box.y * scale, box.br().x * scale,
                                 box.br().y * scale, word.text});
        }
    };
    if (!outside.empty()) {
        set_image(ocr, outside, image_dpi);
        const cv::Rect page({}, outside.size());
        append(read_region(ocr, page, tesseract::PSM_AUTO, Preparation::Cleaned, {}, 1, false),
               page);
    }

    struct Initial {
        const CellRegion& cell;
        CellLayout layout;
        Candidate reading;
    };
    std::vector<Initial> initial;
    for (const auto& cell : cells) {
        if (cell.ocr_bounds) *cell.ocr_bounds = {};
        auto layout = analyze_cell(cleaned(cell.bounds), image_dpi);
        if (!layout) continue;
        // SetRectangle clears recognition results but keeps the page image.
        if (initial.empty()) set_image(ocr, cleaned, image_dpi);
        auto first = read_region(ocr, layout->bounds + cell.bounds.tl(), layout->mode,
                                 Preparation::Cleaned, -cell.bounds.tl(), 1, cell.pale);
        first.source = layout->bounds;
        evaluate(first, *layout, image_dpi);
        if (cell.profile && !first.below_confidence && !layout->multiline && !first.doubtful &&
            first.score >= profile_score)
            cell.profile->observe(first.text, cell.row);
        // Only a possible retry needs the cell-sized mask for coverage scoring.
        if (!first.doubtful && (!cell.profile || first.score >= profile_score || layout->multiline))
            layout->ink.release();
        initial.push_back({cell, std::move(*layout), std::move(first)});
    }
    // Freeze first-pass evidence before retrying; later guesses never vote.
    for (auto& [cell, layout, first] : initial) {
        const auto type = cell.profile ? cell.profile->type() : Content::Unknown;
        const bool contextual = !first.below_confidence && !layout.multiline &&
                                !layout.content.empty() && suspect(first, type);
        std::vector<Candidate> candidates;
        candidates.push_back(std::move(first));
        if (!gray.empty() && (candidates.front().doubtful || contextual)) {
            ++stats.retried_cells;
            while (candidates.size() < max_attempts) {
                candidates.push_back(retry_cell(ocr, gray(cell.bounds), layout, image_dpi,
                                                cell.pale, candidates.size() == 2, contextual));
                evaluate(candidates.back(), layout, image_dpi);
                if (!candidates.back().below_confidence && !candidates.back().text.empty() &&
                    candidates.back().text == candidates.front().text)
                    break;
            }
        }
        auto& winner = candidates[contextual ? select_contextual(candidates, type)
                                             : select_candidate(candidates)];
        winner.attempts = candidates.size();
        stats.calls += winner.attempts;
        stats.retries += winner.attempts - 1;
        if (cell.ocr_bounds) *cell.ocr_bounds = winner.source + cell.bounds.tl();
        if (!winner.below_confidence) append(winner, cell.bounds);
    }
    return words;
}
} // namespace

std::vector<tables_to_json::Word> recognize_cells(const cv::Mat& cleaned,
                                                  const std::vector<CellRegion>& cells,
                                                  tesseract::TessBaseAPI& ocr, int image_dpi) {
    size_t calls;
    return recognize_cells(cleaned, cells, ocr, image_dpi, calls);
}

std::vector<tables_to_json::Word> recognize_cells(const cv::Mat& cleaned,
                                                  const std::vector<CellRegion>& cells,
                                                  tesseract::TessBaseAPI& ocr, int image_dpi,
                                                  size_t& calls) {
    CellStats stats;
    auto words = recognize_cells(cleaned, cleaned, cells, ocr, image_dpi, stats);
    calls = stats.calls;
    return words;
}

std::vector<tables_to_json::Word> recognize_cells(const cv::Mat& cleaned, const cv::Mat& gray,
                                                  const std::vector<CellRegion>& cells,
                                                  tesseract::TessBaseAPI& ocr, int image_dpi,
                                                  CellStats& stats) {
    return recognize_regions(cleaned, cells, ocr, image_dpi, {}, gray, stats);
}

std::vector<parsing::tables_to_json::Word>
recognize_image(const cv::Mat& bgr, tesseract::TessBaseAPI& ocr, int image_dpi) {
    if (bgr.empty() || bgr.dims != 2 || bgr.type() != CV_8UC3)
        throw std::invalid_argument("OCR expects a nonempty CV_8UC3 BGR image.");
    if (image_dpi <= 0) throw std::invalid_argument("OCR image DPI must be positive.");

    cv::Mat rgb;
    cv::cvtColor(bgr, rgb, cv::COLOR_BGR2RGB);
    const auto detected = line_detection::detect(bgr, {0.02, true});
    auto mask = line_detection::rasterize(detected, rgb.size());
    tables_to_json::restore_rule_junctions(mask, bgr, detected, 72.0 / image_dpi);
    tables_to_json::remove_crossing_scratches(mask, 72.0 / image_dpi);
    const auto cells = find_cells(mask);
    const auto cleaned = prepare_page(rgb, detected, mask, cells, image_dpi);
    cv::Mat outside = cleaned.clone();
    for (const auto& cell : cells) outside(cell).setTo(cv::Scalar(255, 255, 255));

    std::vector<CellRegion> regions;
    for (const auto& cell : cells) regions.push_back({cell, false});
    CellStats stats;
    return recognize_regions(cleaned, regions, ocr, image_dpi, outside, {}, stats);
}

void process_pdf(const fs::path& input, const std::string& languages) {
    if (input.is_absolute() || !fs::is_regular_file(input))
        throw std::runtime_error("Pass a relative path to an existing PDF file.");
    std::unique_ptr<poppler::document> document(poppler::document::load_from_file(input.string()));
    if (!document || document->is_locked() || document->pages() == 0)
        throw std::runtime_error("Cannot open PDF: invalid, empty, or password protected.");
    if (!poppler::page_renderer::can_render())
        throw std::runtime_error("Poppler rendering support is unavailable.");
    const fs::path output = fs::path("output/text_layer_docs") / input.filename();
    fs::create_directories(output.parent_path());
    if (fs::exists(output)) throw std::runtime_error("Output already exists: " + output.string());
    tesseract::TessBaseAPI ocr;
    if (ocr.Init(nullptr, languages.c_str(), tesseract::OEM_LSTM_ONLY) != 0)
        throw std::runtime_error("Cannot initialize OCR languages: " + languages);
    io::Temporary temporary_owner((fs::absolute(output.parent_path()) / ".ocr-XXXXXX").string(),
                                  true, "Cannot create temporary directory.");
    const fs::path& temporary = temporary_owner.path();
    try {
        poppler::page_renderer renderer;
        renderer.set_image_format(poppler::image::format_rgb24);
        renderer.set_render_hint(poppler::page_renderer::antialiasing, true);
        renderer.set_render_hint(poppler::page_renderer::text_antialiasing, true);
        std::vector<std::string> pages{"--empty", "--pages"};
        for (int index = 0; index < document->pages(); ++index) {
            std::unique_ptr<poppler::page> page(document->create_page(index));
            if (!page) throw std::runtime_error("Cannot load page.");
            auto rendered = pdf::render(renderer, *page, dpi);
            if (!rendered.is_valid() || rendered.format() != poppler::image::format_rgb24)
                throw std::runtime_error("Cannot render page.");
            cv::Mat rgb(rendered.height(), rendered.width(), CV_8UC3, rendered.data(),
                        rendered.bytes_per_row());
            cv::Mat bgr;
            cv::cvtColor(rgb, bgr, cv::COLOR_RGB2BGR);
            // The shorter detection threshold retains local cell dividers.
            const auto detected = line_detection::detect(bgr, {0.02, true});
            auto mask = line_detection::rasterize(detected, rgb.size());
            tables_to_json::restore_rule_junctions(mask, bgr, detected, 72.0 / dpi);
            tables_to_json::remove_crossing_scratches(mask, 72.0 / dpi);
            const auto cells = find_cells(mask);
            const auto cleaned = prepare_page(rgb, detected, mask, cells, dpi);
            cv::Mat outside = cleaned.clone();
            for (const auto& cell : cells) outside(cell).setTo(cv::Scalar(255, 255, 255));
            const std::string base = (temporary / ("regions-" + std::to_string(index))).string();
            size_t recognized = 0;
            {
                tesseract::TessPDFRenderer pdf(base.c_str(), ocr.GetDatapath(), true);
                if (!pdf.BeginDocument("")) throw std::runtime_error("Cannot start text PDF.");
                auto outside_image = make_pix(outside);
                recognize_region(ocr, pdf, outside_image.get(), {0, 0, rgb.cols, rgb.rows},
                                 tesseract::PSM_AUTO);
                auto cell_image = make_pix(cleaned);
                for (const auto& cell : cells) {
                    const auto layout = analyze_cell(cleaned(cell), dpi);
                    if (!layout) continue;
                    // The PDF renderer needs a fitted baseline. Word and character
                    // modes can emit invalid text matrices for offset rectangles.
                    const auto mode = layout->mode == tesseract::PSM_SINGLE_BLOCK
                                          ? layout->mode
                                          : tesseract::PSM_SINGLE_LINE;
                    recognize_region(ocr, pdf, cell_image.get(), layout->bounds + cell.tl(), mode);
                    ++recognized;
                }
                if (!pdf.EndDocument() || !pdf.happy())
                    throw std::runtime_error("Cannot finish text PDF.");
            }
            const auto combined = merge_regions(base + ".pdf", recognized + 1, temporary,
                                                "page-" + std::to_string(index));
            pages.push_back(combined.string());
            pages.push_back("1");
            fs::remove(base + ".pdf");
            std::cout << "Page " << index + 1 << '/' << document->pages() << ": " << recognized
                      << " cells recognized, outside text processed\n";
        }
        const auto layer = temporary / "text.pdf";
        pages.push_back("--");
        pages.push_back(layer.string());
        run_qpdf(pages);
        const auto result = temporary / "result.pdf";
        run_qpdf(
            {fs::absolute(input).string(), "--overlay", layer.string(), "--", result.string()});
        io::publish(result, output);
        fs::remove_all(temporary);
    } catch (...) {
        std::error_code ignored;
        fs::remove_all(temporary, ignored);
        throw;
    }
    std::cout << "Saved: " << output.string() << '\n';
}

} // namespace parsing::text_layer_pdf
