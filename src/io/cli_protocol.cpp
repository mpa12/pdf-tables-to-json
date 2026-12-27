#include "io/cli_protocol.h"
#include "io/files.h"
#include "io/subprocess.h"
#include <csignal>
#include <system_error>
#include <nlohmann/json.hpp>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <set>
#include <vector>
#include <regex>
#include <cerrno>
#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>

namespace parsing::cli {
namespace {
namespace fs = std::filesystem;
using Json = nlohmann::ordered_json;
struct Failure : std::runtime_error {
    std::string code;
    Failure(std::string c, const std::string& message)
        : std::runtime_error(message), code(std::move(c)) {}
};
void require(bool condition, const std::string& message) {
    if (!condition) throw Failure("invalid_request", message);
}
bool occupied(const fs::path& path) {
    return fs::exists(fs::symlink_status(path));
}
fs::path absolute_path(const Json& value, const char* field) {
    require(value.is_string(), std::string(field) + " must be an absolute path string.");
    const auto text = value.get<std::string>();
    require(!text.empty() && text.find('\0') == std::string::npos && fs::path(text).is_absolute(),
            std::string(field) + " must be an absolute path without NUL.");
    return fs::path(text).lexically_normal();
}
Json read_json(const fs::path& path, const char* code) {
    try {
        std::ifstream stream(path);
        if (!stream) throw std::runtime_error("Cannot open JSON file.");
        return Json::parse(stream);
    } catch (const std::exception& e) {
        throw Failure(code, e.what());
    }
}
void run_legacy(const fs::path& executable, const fs::path& workspace,
                std::vector<std::string> arguments, bool capture) {
    arguments.insert(arguments.begin(), executable.string());
    std::vector<char*> argv;
    for (auto& argument : arguments) argv.push_back(argument.data());
    argv.push_back(nullptr);
    std::cout.flush();
    std::cerr.flush();
    const pid_t child = fork();
    if (child == -1)
        throw std::system_error(errno, std::generic_category(), "Cannot fork CLI worker");
    if (child == 0) {
        if (chdir(workspace.c_str()) != 0)
            io::exit_child_error("Cannot enter workspace, errno=", errno, 126);
        int target = STDERR_FILENO;
        if (capture) target = open("result.json", O_WRONLY | O_CREAT | O_EXCL, 0600);
        if (target < 0) io::exit_child_error("Cannot open result.json, errno=", errno, 126);
        if (dup2(target, STDOUT_FILENO) == -1)
            io::exit_child_error("Cannot redirect stdout, errno=", errno, 126);
        if (capture && target != STDOUT_FILENO && close(target) != 0)
            io::exit_child_error("Cannot close result descriptor, errno=", errno, 126);
        execv(executable.c_str(), argv.data());
        io::exit_child_error("Cannot execute CLI worker, errno=", errno, 127);
    }
    int status;
    while (waitpid(child, &status, 0) == -1) {
        if (errno != EINTR)
            throw std::system_error(errno, std::generic_category(), "Cannot wait for CLI worker");
    }
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0)
        throw Failure("processing_error", "Legacy worker failed; see stderr for diagnostics.");
}
void publish(const fs::path& source, const fs::path& destination) {
    // Write a sibling temporary first, then atomically link without replacing any entry.
    const auto temporary = io::Temporary::file(destination.string() + ".tmp.XXXXXX",
                                               "Cannot create publication temporary file");
    fs::copy_file(source, temporary.path(), fs::copy_options::overwrite_existing);
    try {
        io::publish(temporary.path(), destination);
    } catch (const fs::filesystem_error& error) {
        if (error.code() == std::errc::file_exists)
            throw Failure("output_exists", "Output already exists.");
        throw;
    }
}
Json execute(const Json& request, const std::string& op) {
    require(request.is_object(), "Request must be an object.");
    const std::set<std::string> fields{"protocolVersion", "input", "output", "workspace",
                                       "options"};
    for (const auto& item : request.items())
        require(fields.count(item.key()), "Unknown request field: " + item.key());
    require(request.contains("protocolVersion") && request["protocolVersion"].is_number_integer() &&
                request["protocolVersion"] == 1,
            "protocolVersion must be integer 1.");
    require(request.contains("input") && request.contains("workspace"),
            "input and workspace are required.");
    const fs::path input = absolute_path(request["input"], "input");
    const fs::path workspace = absolute_path(request["workspace"], "workspace");
    require(fs::is_directory(workspace), "workspace must be an existing directory.");
    fs::path output;
    if (request.contains("output")) output = absolute_path(request["output"], "output");
    const Json options = request.value("options", Json::object());
    require(options.is_object(), "options must be an object.");
    std::set<std::string> allowed;
    if (op == "pdf_extract_tables") allowed = {"workers", "textMode"};
    if (op == "pdf_enhance_contrast") allowed = {"threshold"};
    if (op == "pdf_denoise") allowed = {"maxArea", "threshold"};
    if (op == "pdf_add_text_layer") allowed = {"languages"};
    for (const auto& item : options.items()) {
        require(allowed.count(item.key()), "Unknown option for " + op + ": " + item.key());
        if (item.key() == "textMode") {
            require(item.value().is_string() &&
                        (item.value() == "auto" || item.value() == "native"),
                    "textMode must be the string auto or native.");
        } else if (item.key() == "languages") {
            require(item.value().is_string(), "languages must be a string.");
            require(std::regex_match(item.value().get<std::string>(),
                                     std::regex("[A-Za-z0-9_]+(\\+[A-Za-z0-9_]+)*")),
                    "languages must contain language identifiers separated by '+'.");
        } else {
            const int minimum = item.key() == "threshold" && op == "pdf_enhance_contrast" ? 0 : 1;
            const int maximum = item.key() == "workers" ? 32 : item.key() == "maxArea" ? 1000 : 255;
            require(item.value().is_number_integer() && item.value() >= minimum &&
                        item.value() <= maximum,
                    item.key() + " must be an integer in " + std::to_string(minimum) + ".." +
                        std::to_string(maximum) + ".");
        }
    }
    if (!fs::is_regular_file(input))
        throw Failure("invalid_input", "input must be an existing regular file.");
    std::ifstream readable(input, std::ios::binary);
    if (!readable) throw Failure("invalid_input", "Cannot read input.");
    if (!output.empty() && occupied(output))
        throw Failure("output_exists", "Output already exists.");
    // Atomically claim this workspace. Never reuse stale artifacts or overwrite staged input.
    if (!fs::create_directory(workspace / ".cli-protocol"))
        throw Failure("invalid_request", "workspace has already been used by the protocol.");
    require(!occupied(workspace / "input") && !occupied(workspace / "output") &&
                !occupied(workspace / "result.json"),
            "workspace contains reserved paths: input, output or result.json.");
    fs::create_directory(workspace / "input");
    const std::string filename = "document.pdf";
    const fs::path staged = fs::path("input") / filename;
    fs::copy_file(input, workspace / staged);
    std::vector<std::string> arguments;
    if (op == "pdf_extract_tables_debug") arguments.emplace_back("--legacy");
    arguments.push_back(staged.string());
    if (op == "pdf_extract_tables") {
        arguments.push_back(std::to_string(options.value("workers", 2)));
        if (options.contains("textMode")) {
            arguments.emplace_back("--text-mode");
            arguments.push_back(options.at("textMode").get<std::string>());
        }
    }
    if (op == "pdf_enhance_contrast")
        arguments.push_back(std::to_string(options.value("threshold", 180)));
    if (op == "pdf_denoise") {
        arguments.push_back(std::to_string(options.value("maxArea", 4)));
        arguments.push_back(std::to_string(options.value("threshold", 245)));
    }
    if (op == "pdf_add_text_layer")
        arguments.push_back(options.value("languages", std::string("rus+eng")));
    run_legacy(fs::canonical("/proc/self/exe"), workspace, arguments, op == "pdf_extract_tables");
    Json response{{"protocolVersion", 1}, {"status", "ok"}, {"artifacts", Json::object()}};
    const std::map<std::string, std::string> directories{
        {"pdf_enhance_contrast", "contrast_docs"},
        {"pdf_denoise", "denoise_docs"},
        {"pdf_deskew", "rotated_docs"},
        {"pdf_highlight_lines", "red_lines"},
        {"pdf_filter_table_pages", "detect_tables_docs"},
        {"pdf_add_text_layer", "text_layer_docs"},
        {"pdf_extract_tables_from_text_layer", "json_docs"}};
    fs::path result;
    if (op == "pdf_extract_tables_debug") {
        response["data"] = Json::array();
        for (const auto& stage :
             std::vector<std::pair<std::string, std::string>>{{"contrast", "contrast_docs"},
                                                              {"denoise", "denoise_docs"},
                                                              {"rotated", "rotated_docs"},
                                                              {"detected", "detect_tables_docs"},
                                                              {"textLayer", "text_layer_docs"},
                                                              {"json", "json_docs"}}) {
            const auto path = workspace / "output" / stage.second /
                              (stage.first == "json" ? "document.json" : filename);
            if (fs::is_regular_file(path)) response["artifacts"][stage.first] = path.string();
        }
        response["hasTables"] = response["artifacts"].contains("detected");
        if (response["artifacts"].contains("json")) {
            result = response["artifacts"]["json"].get<std::string>();
            response["data"] = read_json(result, "processing_error");
        }
    } else {
        result =
            op == "pdf_extract_tables"
                ? workspace / "result.json"
                : workspace / "output" / directories.at(op) /
                      (op == "pdf_extract_tables_from_text_layer" ? "document.json" : filename);
        if (op == "pdf_filter_table_pages") {
            response["hasTables"] = fs::is_regular_file(result);
            if (!response["hasTables"].get<bool>()) result.clear();
        }
        if (!result.empty()) {
            if (!fs::is_regular_file(result))
                throw Failure("processing_error", "Expected output is missing.");
            response["artifacts"]["output"] = result.string();
            if (op == "pdf_extract_tables" || op == "pdf_extract_tables_from_text_layer") {
                response["data"] = read_json(result, "processing_error");
                if (!response["data"].is_array())
                    throw Failure("processing_error", "Expected an output array.");
                response["hasTables"] = !response["data"].empty();
            }
        }
    }
    if (!output.empty() && !result.empty()) {
        publish(result, output);
        response["artifacts"][op == "pdf_extract_tables_debug" ? "json" : "output"] =
            output.string();
    }
    return response;
}
} // namespace
int handle_request(int argc, char** argv, const char* operation) {
    bool machine = false;
    for (int i = 1; i < argc; ++i)
        if (std::string(argv[i]) == "--request-json") machine = true;
    if (!machine) return -1;
    Json response;
    int status = 0;
    try {
        require(argc == 3 && std::string(argv[1]) == "--request-json",
                "Usage: binary --request-json /absolute/request.json");
        const fs::path path = absolute_path(Json(argv[2]), "request path");
        response = execute(read_json(path, "invalid_request"), operation);
    } catch (const Failure& error) {
        status = 1;
        response = {{"protocolVersion", 1},
                    {"status", "error"},
                    {"error", {{"code", error.code}, {"message", error.what()}}}};
    } catch (const std::exception& error) {
        status = 1;
        response = {{"protocolVersion", 1},
                    {"status", "error"},
                    {"error", {{"code", "processing_error"}, {"message", error.what()}}}};
    }
    // A disconnected reader must produce a checked write error, not terminate the CLI.
    std::signal(SIGPIPE, SIG_IGN);
    try {
        std::cout << response.dump(-1, ' ', false, Json::error_handler_t::replace) << '\n';
        std::cout.flush();
        if (!std::cout) throw std::ios_base::failure("stdout write failed");
    } catch (const std::exception& error) {
        std::cerr << "Cannot write protocol response to stdout: " << error.what() << '\n';
        return 1;
    }
    return status;
}
} // namespace parsing::cli
