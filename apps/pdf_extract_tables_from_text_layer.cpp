#include "io/cli_protocol.h"
#include "tables/pdf_extract_tables_from_text_layer.h"
#include <exception>
#include <iostream>

using namespace parsing::tables_to_json;

int main(int argc, char** argv) {
    const int protocol_status =
        parsing::cli::handle_request(argc, argv, "pdf_extract_tables_from_text_layer");
    if (protocol_status != -1) return protocol_status;
    if (argc != 2) {
        std::cerr << "Usage: pdf_extract_tables_from_text_layer output/text_layer_docs/1.pdf\n";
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
