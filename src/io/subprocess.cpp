#include "io/subprocess.h"
#include <cerrno>
#include <stdexcept>
#include <sys/wait.h>
#include <unistd.h>

namespace parsing::io {
int run_process(const std::string& executable, const std::vector<std::string>& arguments,
                bool search_path, const std::string& start_error, const std::string& wait_error) {
    std::vector<char*> argv{const_cast<char*>(executable.c_str())};
    for (const auto& argument : arguments) argv.push_back(const_cast<char*>(argument.c_str()));
    argv.push_back(nullptr);
    const pid_t child = fork();
    if (child < 0) throw std::runtime_error(start_error);
    if (child == 0) {
        if (search_path)
            execvp(argv[0], argv.data());
        else
            execv(argv[0], argv.data());
        _exit(127);
    }
    int status = 0;
    pid_t waited;
    do {
        waited = waitpid(child, &status, 0);
    } while (waited < 0 && errno == EINTR);
    if (waited < 0) throw std::runtime_error(wait_error);
    return status;
}
} // namespace parsing::io
