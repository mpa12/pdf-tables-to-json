#include "debug/trace_pdf.h"
#include "io/cli_protocol.h"
#include "io/cli_text_mode.h"
#include <opencv2/core.hpp>
#include <string_view>
#include "pipeline/pdf_extract_tables_debug.h"

using namespace parsing::process_pdf_debug;

int main(int argc, char** argv) {
    const int protocol_status =
        parsing::cli::handle_request(argc, argv, "pdf_extract_tables_debug");
    if (protocol_status != -1) return protocol_status;
    const bool legacy = argc > 1 && std::string_view(argv[1]) == "--legacy";
    try {
        if (legacy && argc == 3) {
            process_pdf_debug(argv[2], fs::canonical("/proc/self/exe").parent_path());
            return 0;
        }
        const auto mode = legacy ? std::nullopt : parsing::cli::parse_text_mode(argc, argv, 2);
        if (!mode) {
            std::cerr << "Usage: pdf_extract_tables_debug <input.pdf> [--text-mode auto|native]\n"
                         "       pdf_extract_tables_debug --legacy <input.pdf>\n";
            return 2;
        }
        cv::setNumThreads(1);
        parsing::debug::trace_pdf(argv[1], nullptr, *mode);
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Error: " << error.what() << '\n';
        return 1;
    }
}
