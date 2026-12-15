#include "io/cli_protocol.h"
#include "codes/extract_codes.h"

using namespace parsing::extract_codes;

int main(int argc, char** argv) {
    const int protocol_status = parsing::cli::handle_request(argc, argv, "extract_codes");
    if (protocol_status != -1) return protocol_status;
    if (argc != 2) {
        std::cerr << "Usage: extract_codes output/json_docs/1.json\n";
        return 2;
    }
    try {
        process_json(argv[1]);
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Error: " << error.what() << '\n';
        return 1;
    }
}
