#include "io/cli_protocol.h"
#include "pipeline/process_pdf.h"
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
    const int protocol_status = parsing::cli::handle_request(argc, argv, "process_pdf");
    if (protocol_status != -1) return protocol_status;
    if (argc < 2 || argc > 3) {
        std::cerr << "Usage: process_pdf documents/1.pdf [workers: 1..32, default 2]\n";
        return 2;
    }
    try {
        size_t workers = 2;
        if (argc == 3) {
            const std::string value(argv[2]);
            if (value.empty() || value.find_first_not_of("0123456789") != std::string::npos)
                throw std::runtime_error("Worker count must be between 1 and 32.");
            workers = std::stoul(value);
        }
        {
            SilenceDiagnostics silence;
            process_pdf(argv[1], workers);
        }
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Error: " << error.what() << '\n';
        return 1;
    }
}
