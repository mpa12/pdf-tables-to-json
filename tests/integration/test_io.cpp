#include "io/files.h"
#include "io/subprocess.h"
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <sys/wait.h>
namespace fs = std::filesystem;
using namespace parsing::io;
void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}
int main() {
    try {
        fs::path removed_directory;
        {
            Temporary directory((fs::temp_directory_path() / "parsing-io-XXXXXX").string(), true,
                                "temporary directory");
            removed_directory = directory.path();
            const auto read_bytes = [](const fs::path& path) {
                std::ifstream input(path, std::ios::binary);
                require(input.is_open(), "cannot read published output");
                return std::string(std::istreambuf_iterator<char>(input),
                                   std::istreambuf_iterator<char>());
            };
            const auto output = directory.path() / "result";
            fs::path removed;
            {
                Temporary file((directory.path() / "file-XXXXXX").string(), false,
                               "temporary file");
                Temporary replacement((directory.path() / "replacement-XXXXXX").string(), false,
                                      "replacement file");
                removed = file.path();
                std::ofstream(file.path(), std::ios::binary) << "complete";
                std::ofstream(replacement.path(), std::ios::binary) << "replaced";
                require(read_bytes(file.path()) == "complete" &&
                            read_bytes(replacement.path()) == "replaced",
                        "distinct publication sources must be initialized");
                publish(file.path(), output);
                require(read_bytes(output) == "complete", "published output bytes changed");
                bool refused = false;
                try {
                    publish(replacement.path(), output);
                } catch (const fs::filesystem_error& error) {
                    require(error.code() == std::errc::file_exists,
                            "publication failed for the wrong reason");
                    refused = true;
                }
                require(refused, "existing output must be rejected");
                require(read_bytes(output) == "complete", "existing output bytes replaced");
                const auto link = directory.path() / "dangling";
                fs::create_symlink("missing", link);
                refused = false;
                try {
                    publish(replacement.path(), link);
                } catch (const fs::filesystem_error&) {
                    refused = true;
                }
                require(refused && fs::is_symlink(link) && fs::read_symlink(link) == "missing",
                        "dangling symlink replaced");
            }
            require(!fs::exists(removed), "temporary file leaked");
            require(read_bytes(output) == "complete", "published output lost after source cleanup");
        }
        require(!fs::exists(removed_directory), "temporary directory leaked");
        const auto status =
            run_process("/usr/bin/test", {"spaces ; $(false)", "=", "spaces ; $(false)"}, false,
                        "start", "wait");
        require(WIFEXITED(status) && WEXITSTATUS(status) == 0, "argument boundaries changed");
        const auto missing = run_process("/missing/parsing-program", {}, false, "start", "wait");
        require(WIFEXITED(missing) && WEXITSTATUS(missing) == 127, "exec failure status lost");
        const auto failure = run_process("false", {}, true, "start", "wait");
        require(WIFEXITED(failure) && WEXITSTATUS(failure) != 0, "failure status lost");
        std::cout << "All IO tests passed\n";
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
