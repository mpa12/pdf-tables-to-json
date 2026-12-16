#include "io/cli_integer.h"
#include "io/cli_protocol.h"
#include "pdf/pdf_enhance_contrast.h"

using namespace parsing::contrast_pdf;

int main(int argc, char** argv) {
    const int protocol_status = parsing::cli::handle_request(argc, argv, "pdf_enhance_contrast");
    if (protocol_status != -1) return protocol_status;
    if (argc != 2 && argc != 3) {
        std::cerr
            << "Usage: pdf_enhance_contrast documents/1.pdf [threshold: 0-255, default 180]\n";
        return 2;
    }
    try {
        int threshold = default_threshold;
        if (argc == 3) {
            threshold = parsing::cli::parse_unsigned_decimal<int>(
                argv[2], "Threshold must be an integer from 0 to 255.");
        }
        process_pdf(argv[1], threshold);
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Error: " << error.what() << '\n';
        return 1;
    }
}
