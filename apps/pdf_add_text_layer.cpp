#include "io/cli_protocol.h"
#include "ocr/pdf_add_text_layer.h"
#include <iostream>

using namespace parsing::text_layer_pdf;

int main(int argc, char** argv) {
    const int protocol_status = parsing::cli::handle_request(argc, argv, "pdf_add_text_layer");
    if (protocol_status != -1) return protocol_status;
    if (argc < 2 || argc > 3) {
        std::cerr << "Usage: pdf_add_text_layer documents/1.pdf [rus+eng]\n";
        return 2;
    }
    try {
        process_pdf(argv[1], argc == 3 ? argv[2] : "rus+eng");
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Error: " << error.what() << '\n';
        return 1;
    }
}
