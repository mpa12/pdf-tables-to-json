#include "pipeline/pdf_extract_tables.h"
#include "pipeline/page_processing.h"
#include "ocr/cell_recognition.h"
#include <algorithm>
#include <atomic>
#include <exception>
#include <future>
#include <ostream>
#include <stdexcept>

namespace parsing::process_pdf {
namespace {
ProcessingResult run(const fs::path& input, size_t workers, std::vector<PageMetrics>* pages,
                     debug::PageObserver* observer = nullptr) {
    if (!fs::is_regular_file(input))
        throw std::runtime_error("Pass a path to an existing PDF file.");
    if (workers < 1 || workers > 32)
        throw std::runtime_error("Worker count must be between 1 and 32.");
    detail::DocumentReader reader(input);
    const int count = reader.page_count();
    std::vector<PageResult> results(count);
    if (pages) pages->assign(count, {});
    std::atomic<int> next{0};
    std::atomic<bool> stopped{false};
    const auto task_count = std::min(workers, static_cast<size_t>(count));
    std::vector<std::future<void>> tasks;
    tasks.reserve(task_count);
    const auto work = [&reader, &results, &next, &stopped, count, pages, observer]() {
        try {
            // OCR state belongs to one worker and is reused across its pages.
            text_layer_pdf::WorkerOcr ocr;
            while (!stopped) {
                const int index = next.fetch_add(1);
                if (index >= count) break;
                auto* metrics = pages ? &(*pages)[index] : nullptr;
                results[index] = detail::process_page(reader, index, ocr, metrics, observer);
            }
        } catch (...) {
            stopped = true;
            throw;
        }
    };
    // A launch failure must also stop and join previously started workers.
    std::exception_ptr error;
    try {
        for (size_t i = 0; i < task_count; ++i)
            tasks.push_back(std::async(std::launch::async, work));
    } catch (...) {
        stopped = true;
        error = std::current_exception();
    }
    for (auto& task : tasks) {
        try {
            task.get();
        } catch (...) {
            if (!error) error = std::current_exception();
        }
    }
    if (error) std::rethrow_exception(error);
    return results;
}

} // namespace

ProcessingResult detail::process_with_observer(const fs::path& input, debug::PageObserver& observer,
                                               std::vector<PageMetrics>* pages) {
    return run(input, 1, pages, &observer);
}

ProcessingResult process_pdf(const fs::path& input, size_t workers) {
    return run(input, workers, nullptr);
}

ProcessingResult measure_pdf(const fs::path& input, size_t workers,
                             std::vector<PageMetrics>& pages) {
    return run(input, workers, &pages);
}

void write_result(std::ostream& out, const ProcessingResult& result) {
    out << '[';
    bool first = true;
    int kept = 0;
    for (const auto& page : result) {
        if (!page.kept) continue;
        ++kept;
        // Match debug numbering: pages without tables were removed from its PDF.
        for (const auto& table : page.tables) {
            out << (first ? "\n" : ",\n");
            tables_to_json::write_table(out, kept, table);
            first = false;
        }
    }
    out << (first ? "]\n" : "\n]\n");
}
} // namespace parsing::process_pdf
