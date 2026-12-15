#include "io/cli_integer.h"
#include "io/cli_protocol.h"
#include "pdf/denoise_pdf.h"

using namespace parsing::denoise_pdf;

int main(int argc, char** argv) {
    const int protocol_status = parsing::cli::handle_request(argc, argv, "denoise_pdf");
    if (protocol_status != -1) return protocol_status;
    if (argc < 2 || argc > 4) {
        std::cerr << "Usage: denoise_pdf documents/1.pdf [max_area: 1-1000, default 4] "
                     "[threshold: 1-255, default 245]\n";
        return 2;
    }
    try {
        const int max_area = argc >= 3 ? parsing::cli::parse_unsigned_decimal<int>(
                                             argv[2], "Options must be positive integers.")
                                       : default_max_area;
        const int threshold = argc >= 4 ? parsing::cli::parse_unsigned_decimal<int>(
                                              argv[3], "Options must be positive integers.")
                                        : default_threshold;
        process_pdf(argv[1], max_area, threshold);
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Error: " << error.what() << '\n';
        return 1;
    }
}
