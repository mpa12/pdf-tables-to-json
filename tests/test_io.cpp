#include "io/files.h"
#include "io/subprocess.h"
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <sys/wait.h>
namespace fs = std::filesystem;
using namespace parsing::io;
void require(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); }
int main() {
    try {
        Temporary directory("/tmp/parsing-io-XXXXXX", true, "temporary directory");
        fs::path removed;
        {
            Temporary file((directory.path() / "file-XXXXXX").string(), false, "temporary file");
            removed = file.path();
            std::ofstream(file.path()) << "complete";
            const auto output = directory.path() / "result";
            publish(file.path(), output);
            bool refused = false;
            try { publish(file.path(), output); } catch (const fs::filesystem_error&) { refused = true; }
            require(refused && fs::file_size(output) == 8, "existing output replaced");
            const auto link = directory.path() / "dangling";
            fs::create_symlink("missing", link);
            refused = false;
            try { publish(file.path(), link); } catch (const fs::filesystem_error&) { refused = true; }
            require(refused && fs::is_symlink(link), "dangling symlink replaced");
        }
        require(!fs::exists(removed), "temporary file leaked");
        const auto status = run_process("/usr/bin/test", {"spaces ; $(false)", "=", "spaces ; $(false)"}, false, "start", "wait");
        require(WIFEXITED(status) && WEXITSTATUS(status) == 0, "argument boundaries changed");
        const auto missing = run_process("/missing/parsing-program", {}, false, "start", "wait");
        require(WIFEXITED(missing) && WEXITSTATUS(missing) == 127, "exec failure status lost");
        const auto failure = run_process("false", {}, true, "start", "wait");
        require(WIFEXITED(failure) && WEXITSTATUS(failure) != 0, "failure status lost");
        std::cout << "All IO tests passed\n";
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
