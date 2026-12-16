#include "io/cli_protocol.h"
#include "pipeline/pdf_extract_tables_debug.h"

using namespace parsing::process_pdf_debug;

int main(int argc, char** argv) {
    const int protocol_status =
        parsing::cli::handle_request(argc, argv, "pdf_extract_tables_debug");
    if (protocol_status != -1) return protocol_status;
    if (argc != 2) {
        std::cerr << "Usage: pdf_extract_tables_debug documents/1.pdf\n";
        return 2;
    }
    try {
        process_pdf_debug(argv[1], fs::canonical("/proc/self/exe").parent_path());
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Error: " << error.what() << '\n';
        return 1;
    }
}
