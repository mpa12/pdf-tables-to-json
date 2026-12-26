#include "io/subprocess.h"
#include <cerrno>
#include <system_error>
#include <cstring>
#include <sys/wait.h>
#include <unistd.h>

namespace parsing::io {
[[noreturn]] void exit_child_error(const char* operation, int error, int status) noexcept {
    char digits[16];
    char* end = digits + sizeof(digits);
    char* first = end;
    *--first = '\n';
    do {
        *--first = static_cast<char>('0' + error % 10);
        error /= 10;
    } while (error);
    const auto prefix = write(STDERR_FILENO, operation, std::strlen(operation));
    const auto detail = write(STDERR_FILENO, first, end - first);
    (void)prefix;
    (void)detail;
    _exit(status);
}

int run_process(const std::string& executable, const std::vector<std::string>& arguments,
                bool search_path, const std::string& start_error, const std::string& wait_error) {
    std::vector<char*> argv{const_cast<char*>(executable.c_str())};
    for (const auto& argument : arguments) argv.push_back(const_cast<char*>(argument.c_str()));
    argv.push_back(nullptr);
    const pid_t child = fork();
    if (child < 0) throw std::system_error(errno, std::generic_category(), start_error);
    if (child == 0) {
        if (search_path)
            execvp(argv[0], argv.data());
        else
            execv(argv[0], argv.data());
        exit_child_error("Cannot execute subprocess, errno=", errno, 127);
    }
    int status = 0;
    pid_t waited;
    do {
        waited = waitpid(child, &status, 0);
    } while (waited < 0 && errno == EINTR);
    if (waited < 0) throw std::system_error(errno, std::generic_category(), wait_error);
    return status;
}
} // namespace parsing::io
