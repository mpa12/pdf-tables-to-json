#include "pipeline/process_pdf.h"
#include "pdf/contrast_pdf.h"
#include "pdf/denoise_pdf.h"
#include "pdf/rotate_pdf.h"
#include "tables/detect_tables_pdf.h"
#include "tables/tables_to_json.h"
#include "ocr/text_layer_pdf.h"
#include <nlohmann/json.hpp>
#include <atomic>
#include <future>
#include <mutex>

namespace parsing::process_pdf {
namespace {
using Json = nlohmann::ordered_json;
struct PageResult {
    bool kept = false;
    std::vector<tables_to_json::Table> tables;
};
} // namespace

void process_pdf(const fs::path& input, size_t workers) {
    if (input.is_absolute() || !fs::is_regular_file(input))
        throw std::runtime_error("Pass a relative path to an existing PDF file.");
    if (workers < 1 || workers > 32)
        throw std::runtime_error("Worker count must be between 1 and 32.");
    std::unique_ptr<poppler::document> document(poppler::document::load_from_file(input.string()));
    if (!document || document->is_locked() || document->pages() == 0)
        throw std::runtime_error("Cannot open PDF: invalid, empty, or password protected.");
    if (!poppler::page_renderer::can_render())
        throw std::runtime_error("Poppler rendering support is unavailable.");
    const int count = document->pages();
    std::vector<PageResult> results(count);
    std::atomic<int> next{0};
    std::atomic<bool> stopped{false};
    std::mutex rendering;
    std::vector<std::future<void>> tasks;
    const auto work = [&]() {
        try {
            // OCR state belongs to one worker and is reused across its pages.
            std::unique_ptr<tesseract::TessBaseAPI> ocr;
            while (!stopped) {
                const int index = next.fetch_add(1);
                if (index >= count) break;
                cv::Mat image;
                {
                    // A shared Poppler document is accessed only under this lock.
                    std::lock_guard<std::mutex> lock(rendering);
                    std::unique_ptr<poppler::page> page(document->create_page(index));
                    if (!page)
                        throw std::runtime_error("Cannot load page " + std::to_string(index + 1));
                    poppler::page_renderer renderer;
                    renderer.set_image_format(poppler::image::format_bgr24);
                    renderer.set_render_hint(poppler::page_renderer::antialiasing, true);
                    renderer.set_render_hint(poppler::page_renderer::text_antialiasing, true);
                    auto rendered =
                        renderer.render_page(page.get(), contrast_pdf::dpi, contrast_pdf::dpi);
                    if (!rendered.is_valid() || rendered.format() != poppler::image::format_bgr24)
                        throw std::runtime_error("Cannot render page " + std::to_string(index + 1));
                    image = cv::Mat(rendered.height(), rendered.width(), CV_8UC3, rendered.data(),
                                    rendered.bytes_per_row())
                                .clone();
                }
                const auto gray =
                    contrast_pdf::remove_low_contrast(image, contrast_pdf::default_threshold);
                cv::cvtColor(gray, image, cv::COLOR_GRAY2BGR);
                image = denoise_pdf::remove_noise(image);
                const auto alignment = rotate_pdf::find_alignment(image);
                if (alignment && std::abs(alignment->angle) > 0.001)
                    image = rotate_pdf::rotate_image(image, alignment->angle);
                if (!detect_tables_pdf::has_table(image)) continue;
                if (!ocr) {
                    ocr = std::make_unique<tesseract::TessBaseAPI>();
                    if (ocr->Init(nullptr, "rus+eng", tesseract::OEM_LSTM_ONLY) != 0)
                        throw std::runtime_error("Cannot initialize OCR languages: rus+eng");
                }
                const auto words = text_layer_pdf::recognize_image(image, *ocr);
                results[index].tables = tables_to_json::extract_tables(words, image);
                results[index].kept = true;
            }
        } catch (...) {
            stopped = true;
            throw;
        }
    };
    for (size_t i = 0; i < std::min(workers, static_cast<size_t>(count)); ++i)
        tasks.push_back(std::async(std::launch::async, work));
    // Join every worker before propagating an error or publishing results.
    std::exception_ptr error;
    for (auto& task : tasks) {
        try {
            task.get();
        } catch (...) {
            if (!error) error = std::current_exception();
        }
    }
    if (error) std::rethrow_exception(error);
    Json tables = Json::array();
    int kept = 0;
    for (const auto& page : results) {
        if (!page.kept) continue;
        ++kept;
        // Match debug numbering: pages without tables were removed from its PDF.
        for (const auto& table : page.tables) tables.push_back({{"page", kept}, {"table", table}});
    }
    std::cout << tables.dump(2) << '\n';
    std::cout.flush();
    if (!std::cout) throw std::runtime_error("Cannot write JSON to stdout.");
}
} // namespace parsing::process_pdf
