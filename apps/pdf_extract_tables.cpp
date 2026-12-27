#include "io/cli_integer.h"
#include "io/cli_protocol.h"
#include "io/cli_text_mode.h"
#include "pipeline/pdf_extract_tables.h"
#include <opencv2/core.hpp>
#include <iostream>
#include <stdexcept>
#include <string_view>

using namespace parsing::process_pdf;

int main(int argc, char** argv) {
    if (argc == 2 && std::string_view(argv[1]) == "--version") {
        std::cout << PDF_TOOLS_VERSION << std::endl;
        return std::cout ? 0 : 1;
    }
    const int protocol_status = parsing::cli::handle_request(argc, argv, "pdf_extract_tables");
    if (protocol_status != -1) return protocol_status;
    try {
        const bool has_workers = argc > 2 && std::string_view(argv[2]) != "--text-mode";
        const auto mode = parsing::cli::parse_text_mode(argc, argv, has_workers ? 3 : 2);
        if (!mode) {
            std::cerr << "Usage: pdf_extract_tables <input.pdf> [workers: 1..32, default 2] "
                         "[--text-mode auto|native]\n       pdf_extract_tables --version\n";
            return 2;
        }
        size_t workers = 2;
        if (has_workers) {
            workers = parsing::cli::parse_unsigned_decimal<size_t>(
                argv[2], "Worker count must be between 1 and 32.");
        }
        // Parallelize pages, not individual OpenCV operations within each worker.
        cv::setNumThreads(1);
        const auto result = process_pdf(argv[1], workers, *mode);
        write_result(std::cout, result);
        std::cout.flush();
        if (!std::cout) throw std::runtime_error("Cannot write JSON to stdout.");
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Error: " << error.what() << '\n';
        return 1;
    }
}
