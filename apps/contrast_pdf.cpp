#include "io/cli_protocol.h"
#include "pdf/contrast_pdf.h"

using namespace parsing::contrast_pdf;

int main(int argc, char** argv) {
    const int protocol_status = parsing::cli::handle_request(argc, argv, "contrast_pdf");
    if (protocol_status != -1) return protocol_status;
    if (argc != 2 && argc != 3) {
        std::cerr << "Usage: contrast_pdf documents/1.pdf [threshold: 0-255, default 180]\n";
        return 2;
    }
    try {
        int threshold = default_threshold;
        if (argc == 3) {
            const std::string value(argv[2]);
            if (value.empty() || value.find_first_not_of("0123456789") != std::string::npos) {
                throw std::runtime_error("Threshold must be an integer from 0 to 255.");
            }
            threshold = std::stoi(value);
        }
        process_pdf(argv[1], threshold);
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Error: " << error.what() << '\n';
        return 1;
    }
}
