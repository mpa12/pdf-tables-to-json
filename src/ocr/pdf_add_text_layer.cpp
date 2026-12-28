#include "ocr/pdf_add_text_layer.h"
#include "ocr/cell_layout.h"
#include "pdf/render.h"
#include "io/subprocess.h"
#include "io/files.h"
#include <opencv2/imgproc.hpp>
#include <iostream>
#include <stdexcept>
#include <sys/wait.h>

namespace parsing::text_layer_pdf {

void run_qpdf(const std::vector<std::string>& arguments) {
    const int status =
        io::run_process("qpdf", arguments, io::ExecutableLookup::SearchPath, "Cannot start qpdf.",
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
            std::error_code ignored;
            fs::remove(level[i], ignored);
            fs::remove(level[i + 1], ignored);
            next.push_back(path);
        }
        level = std::move(next);
    }
    return level.front();
}

void recognize_region(tesseract::TessBaseAPI& ocr, tesseract::TessPDFRenderer& pdf, PIX* image,
                      const cv::Rect& region, tesseract::PageSegMode mode) {
    OcrStateGuard guard{ocr};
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
size_t render_regions(const std::string& base, const PreparedPage& page,
                      tesseract::TessBaseAPI& ocr) {
    size_t recognized = 0;
    tesseract::TessPDFRenderer pdf(base.c_str(), ocr.GetDatapath(), true);
    if (!pdf.BeginDocument("")) throw std::runtime_error("Cannot start text PDF.");
    auto outside_image = make_pix(page.outside);
    recognize_region(ocr, pdf, outside_image.get(), {{}, page.outside.size()}, tesseract::PSM_AUTO);
    auto cell_image = make_pix(page.cleaned);
    for (const auto& cell : page.cells) {
        const auto layout = analyze_cell(page.cleaned(cell), dpi);
        if (!layout) continue;
        // The PDF renderer needs a fitted baseline. Word and character
        // modes can emit invalid text matrices for offset rectangles.
        const auto mode =
            layout->mode == tesseract::PSM_SINGLE_BLOCK ? layout->mode : tesseract::PSM_SINGLE_LINE;
        recognize_region(ocr, pdf, cell_image.get(), layout->bounds + cell.tl(), mode);
        ++recognized;
    }
    if (!pdf.EndDocument() || !pdf.happy()) throw std::runtime_error("Cannot finish text PDF.");
    return recognized;
}
} // namespace

void process_pdf(const fs::path& input, const std::string& languages) {
    io::require_relative_pdf(input);
    const auto document = pdf::open_document(input);
    pdf::require_rendering();
    const fs::path output = fs::path("output/text_layer_docs") / input.filename();
    fs::create_directories(output.parent_path());
    if (fs::exists(output)) throw std::runtime_error("Output already exists: " + output.string());
    tesseract::TessBaseAPI ocr;
    if (ocr.Init(nullptr, languages.c_str(), tesseract::OEM_LSTM_ONLY) != 0)
        throw std::runtime_error("Cannot initialize OCR languages: " + languages);
    const auto temporary_owner =
        io::Temporary::directory((fs::absolute(output.parent_path()) / ".ocr-XXXXXX").string(),
                                 "Cannot create temporary directory.");
    const fs::path& temporary = temporary_owner.path();
    const pdf::Renderer renderer(poppler::image::format_rgb24);
    std::vector<std::string> pages{"--empty", "--pages"};
    for (int index = 0; index < document->pages(); ++index) {
        const auto page = pdf::load_page(*document, index, "Cannot load page.");
        auto rendered = renderer.render(*page, dpi, "Cannot render page.");
        const auto rgb = pdf::pixel_view(rendered);
        cv::Mat bgr;
        cv::cvtColor(rgb, bgr, cv::COLOR_RGB2BGR);
        const std::string base = (temporary / ("regions-" + std::to_string(index))).string();
        const size_t recognized = render_regions(base, prepare_page(bgr, rgb, dpi), ocr);
        const auto combined = merge_regions(base + ".pdf", recognized + 1, temporary,
                                            "page-" + std::to_string(index));
        pages.push_back(combined.string());
        pages.push_back("1");
        std::error_code ignored;
        fs::remove(base + ".pdf", ignored);
        std::cout << "Page " << index + 1 << '/' << document->pages() << ": " << recognized
                  << " cells recognized, outside text processed\n";
    }
    const auto layer = temporary / "text.pdf";
    pages.push_back("--");
    pages.push_back(layer.string());
    run_qpdf(pages);
    const auto result = temporary / "result.pdf";
    run_qpdf({fs::absolute(input).string(), "--overlay", layer.string(), "--", result.string()});
    io::publish(result, output);
    std::cout << "Saved: " << output.string() << '\n';
}

} // namespace parsing::text_layer_pdf
