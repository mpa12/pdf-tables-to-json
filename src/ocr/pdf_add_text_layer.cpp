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

// Detection masks describe average stroke geometry, not all ragged/antialiased
// edge pixels in a scan. Add a bounded two-pixel margin only after selecting
// trusted rules. Never grow through connected ink or blank entire cell edges.
cv::Mat clean_for_ocr(const cv::Mat& rgb, const line_detection::Result& long_lines,
                      const cv::Mat& short_mask, const std::vector<cv::Rect>& cells) {
    cv::Mat borders = cv::Mat::zeros(rgb.size(), CV_8UC1);
    for (const auto& cell : cells) cv::rectangle(borders, cell, cv::Scalar(255), 8);
    cv::bitwise_and(borders, short_mask, borders);
    cv::Mat erase = line_detection::rasterize(long_lines, rgb.size());
    cv::bitwise_or(erase, borders, erase);
    cv::dilate(erase, erase, cv::getStructuringElement(cv::MORPH_RECT, {5, 5}));
    cv::Mat cleaned = rgb.clone();
    cleaned.setTo(cv::Scalar(255, 255, 255), erase);
    return cleaned;
}

PixPtr make_pix(const cv::Mat& rgb) {
    PixPtr image(pixCreate(rgb.cols, rgb.rows, 32));
    if (!image) throw std::runtime_error("Cannot allocate OCR image.");
    pixSetResolution(image.get(), dpi, dpi);
    auto* data = pixGetData(image.get());
    const int stride = pixGetWpl(image.get());
    for (int y = 0; y < rgb.rows; ++y) {
        const auto* row = rgb.ptr<cv::Vec3b>(y);
        for (int x = 0; x < rgb.cols; ++x)
            composeRGBPixel(row[x][0], row[x][1], row[x][2], &data[size_t(y) * stride + x]);
    }
    return image;
}

void recognize_region(tesseract::TessBaseAPI& ocr, tesseract::TessPDFRenderer& pdf, PIX* image,
                      const cv::Rect& region, tesseract::PageSegMode mode) {
    ocr.SetPageSegMode(mode);
    ocr.SetImage(image);
    ocr.SetSourceResolution(dpi);
    // Keep the full-page image: rectangle coordinates and PDF dimensions stay
    // in the original page coordinate system, including for small numeric cells.
    ocr.SetRectangle(region.x, region.y, region.width, region.height);
    if (ocr.Recognize(nullptr) != 0 || !pdf.AddImage(&ocr))
        throw std::runtime_error("Cannot recognize or save OCR region.");
    ocr.Clear();
}

std::vector<parsing::tables_to_json::Word>
recognize_image(const cv::Mat& bgr, tesseract::TessBaseAPI& ocr, int image_dpi) {
    if (bgr.empty() || bgr.dims != 2 || bgr.type() != CV_8UC3)
        throw std::invalid_argument("OCR expects a nonempty CV_8UC3 BGR image.");
    if (image_dpi <= 0) throw std::invalid_argument("OCR image DPI must be positive.");

    cv::Mat rgb;
    cv::cvtColor(bgr, rgb, cv::COLOR_BGR2RGB);
    const auto detected = line_detection::detect(bgr, {0.02, true});
    const auto mask = line_detection::rasterize(detected, rgb.size());
    const auto cells = find_cells(mask);
    const auto long_lines = line_detection::detect(bgr, {0.10, true});
    const auto cleaned = clean_for_ocr(rgb, long_lines, mask, cells);
    cv::Mat outside = cleaned.clone();
    for (const auto& cell : cells) outside(cell).setTo(cv::Scalar(255, 255, 255));

    // Clear page state even when recognition or allocation throws; keep Init()
    // and the caller's segmentation mode intact for reuse of the engine.
    struct OcrStateGuard {
        tesseract::TessBaseAPI& api;
        tesseract::PageSegMode mode;
        ~OcrStateGuard() {
            api.Clear();
            api.SetPageSegMode(mode);
        }
    } guard{ocr, ocr.GetPageSegMode()};

    std::vector<parsing::tables_to_json::Word> words;
    const double scale = 72.0 / image_dpi;
    const auto recognize = [&](PIX* image, const cv::Rect& region, tesseract::PageSegMode mode) {
        // make_pix defaults to the PDF pipeline's DPI; this input may differ.
        pixSetResolution(image, image_dpi, image_dpi);
        ocr.SetPageSegMode(mode);
        ocr.SetImage(image);
        ocr.SetSourceResolution(image_dpi);
        ocr.SetRectangle(region.x, region.y, region.width, region.height);
        if (ocr.Recognize(nullptr) != 0) throw std::runtime_error("Cannot recognize OCR region.");
        {
            std::unique_ptr<tesseract::ResultIterator> iterator(ocr.GetIterator());
            if (iterator) {
                do {
                    std::unique_ptr<char[]> text(iterator->GetUTF8Text(tesseract::RIL_WORD));
                    int left, top, right, bottom;
                    if (!text || text[0] == '\0' ||
                        !iterator->BoundingBox(tesseract::RIL_WORD, &left, &top, &right, &bottom))
                        continue;
                    // BoundingBox already includes SetRectangle's offset since
                    // SetImage received the full page, not a cropped cell.
                    words.push_back(
                        {left * scale, top * scale, right * scale, bottom * scale, text.get()});
                } while (iterator->Next(tesseract::RIL_WORD));
            }
        }
        ocr.Clear();
    };

    auto outside_image = make_pix(outside);
    recognize(outside_image.get(), {0, 0, rgb.cols, rgb.rows}, tesseract::PSM_AUTO);
    auto cell_image = make_pix(cleaned);
    for (const auto& cell : cells) recognize(cell_image.get(), cell, tesseract::PSM_SINGLE_BLOCK);
    return words;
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
            auto rendered = renderer.render_page(page.get(), dpi, dpi);
            if (!rendered.is_valid() || rendered.format() != poppler::image::format_rgb24)
                throw std::runtime_error("Cannot render page.");
            cv::Mat rgb(rendered.height(), rendered.width(), CV_8UC3, rendered.data(),
                        rendered.bytes_per_row());
            cv::Mat bgr;
            cv::cvtColor(rgb, bgr, cv::COLOR_RGB2BGR);
            // The shorter detection threshold retains local cell dividers.
            const auto detected = line_detection::detect(bgr, {0.02, true});
            const auto mask = line_detection::rasterize(detected, rgb.size());
            const auto cells = find_cells(mask);
            const auto long_lines = line_detection::detect(bgr, {0.10, true});
            const auto cleaned = clean_for_ocr(rgb, long_lines, mask, cells);
            cv::Mat outside = cleaned.clone();
            for (const auto& cell : cells) outside(cell).setTo(cv::Scalar(255, 255, 255));
            const std::string base = (temporary / ("regions-" + std::to_string(index))).string();
            {
                tesseract::TessPDFRenderer pdf(base.c_str(), ocr.GetDatapath(), true);
                if (!pdf.BeginDocument("")) throw std::runtime_error("Cannot start text PDF.");
                auto outside_image = make_pix(outside);
                recognize_region(ocr, pdf, outside_image.get(), {0, 0, rgb.cols, rgb.rows},
                                 tesseract::PSM_AUTO);
                auto cell_image = make_pix(cleaned);
                for (const auto& cell : cells)
                    recognize_region(ocr, pdf, cell_image.get(), cell, tesseract::PSM_SINGLE_BLOCK);
                if (!pdf.EndDocument() || !pdf.happy())
                    throw std::runtime_error("Cannot finish text PDF.");
            }
            const auto combined = merge_regions(base + ".pdf", cells.size() + 1, temporary,
                                                "page-" + std::to_string(index));
            pages.push_back(combined.string());
            pages.push_back("1");
            fs::remove(base + ".pdf");
            std::cout << "Page " << index + 1 << '/' << document->pages() << ": " << cells.size()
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
