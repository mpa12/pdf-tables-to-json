#include "debug/trace_pdf.h"
#include "io/cli_protocol.h"
#include <opencv2/core.hpp>
#include <string_view>
#include "pipeline/pdf_extract_tables_debug.h"

using namespace parsing::process_pdf_debug;

int main(int argc, char** argv) {
    const int protocol_status =
        parsing::cli::handle_request(argc, argv, "pdf_extract_tables_debug");
    if (protocol_status != -1) return protocol_status;
    const bool legacy = argc > 1 && std::string_view(argv[1]) == "--legacy";
    if (argc != (legacy ? 3 : 2)) {
        std::cerr << "Usage: pdf_extract_tables_debug [--legacy] documents/1.pdf\n";
        return 2;
    }
    try {
        if (legacy) {
            process_pdf_debug(argv[2], fs::canonical("/proc/self/exe").parent_path());
        } else {
            cv::setNumThreads(1);
            parsing::debug::trace_pdf(argv[1]);
        }
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Error: " << error.what() << '\n';
        return 1;
    }
}
