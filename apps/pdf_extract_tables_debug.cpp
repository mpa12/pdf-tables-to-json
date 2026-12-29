#include "debug/trace_pdf.h"
#include "io/cli_protocol.h"
#include "io/cli_text_mode.h"
#include <iostream>
#include <opencv2/core.hpp>

int main(int argc, char** argv) {
    const int protocol_status =
        parsing::cli::handle_request(argc, argv, "pdf_extract_tables_debug");
    if (protocol_status != -1) return protocol_status;
    try {
        const auto mode = parsing::cli::parse_text_mode(argc, argv, 2);
        if (!mode) {
            std::cerr << "Usage: pdf_extract_tables_debug <input.pdf> [--text-mode auto|native]\n";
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
