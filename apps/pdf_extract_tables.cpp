#include "io/cli_integer.h"
#include "io/cli_protocol.h"
#include "pipeline/pdf_extract_tables.h"
#include <fcntl.h>
#include <unistd.h>

using namespace parsing::process_pdf;

namespace {
class SilenceDiagnostics {
    int saved;

  public:
    SilenceDiagnostics() : saved(dup(STDERR_FILENO)) {
        if (saved == -1) throw std::runtime_error("Cannot save stderr.");
        const int sink = open("/dev/null", O_WRONLY);
        if (sink == -1 || dup2(sink, STDERR_FILENO) == -1) {
            if (sink != -1) close(sink);
            close(saved);
            throw std::runtime_error("Cannot suppress library diagnostics.");
        }
        close(sink);
    }
    ~SilenceDiagnostics() {
        dup2(saved, STDERR_FILENO);
        close(saved);
    }
    SilenceDiagnostics(const SilenceDiagnostics&) = delete;
    SilenceDiagnostics& operator=(const SilenceDiagnostics&) = delete;
};
} // namespace

int main(int argc, char** argv) {
    const int protocol_status = parsing::cli::handle_request(argc, argv, "pdf_extract_tables");
    if (protocol_status != -1) return protocol_status;
    if (argc < 2 || argc > 3) {
        std::cerr << "Usage: pdf_extract_tables documents/1.pdf [workers: 1..32, default 2]\n";
        return 2;
    }
    try {
        size_t workers = 2;
        if (argc == 3) {
            workers = parsing::cli::parse_unsigned_decimal<size_t>(
                argv[2], "Worker count must be between 1 and 32.");
        }
        ProcessingResult result;
        {
            SilenceDiagnostics silence;
            result = process_pdf(argv[1], workers);
        }
        write_result(std::cout, result);
        std::cout.flush();
        if (!std::cout) throw std::runtime_error("Cannot write JSON to stdout.");
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Error: " << error.what() << '\n';
        return 1;
    }
}
