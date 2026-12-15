#include "io/cli_protocol.h"
#include "tables/detect_tables_pdf.h"

using namespace parsing::detect_tables_pdf;

int main(int argc, char** argv) {
    const int protocol_status = parsing::cli::handle_request(argc, argv, "detect_tables_pdf");
    if (protocol_status != -1) return protocol_status;
    if (argc != 2) {
        std::cerr << "Usage: detect_tables_pdf documents/1.pdf\n";
        return 2;
    }
    try {
        process_pdf(argv[1]);
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Error: " << error.what() << '\n';
        return 1;
    }
}
