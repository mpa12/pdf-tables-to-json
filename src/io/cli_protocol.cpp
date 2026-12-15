#include "io/cli_protocol.h"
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
    if (child == -1) throw Failure("processing_error", "Cannot fork CLI worker.");
    if (child == 0) {
        if (chdir(workspace.c_str()) != 0) _exit(126);
        int target = STDERR_FILENO;
        if (capture) target = open("result.json", O_WRONLY | O_CREAT | O_EXCL, 0600);
        if (target < 0 || dup2(target, STDOUT_FILENO) == -1) _exit(126);
        if (capture) close(target);
        execv(executable.c_str(), argv.data());
        _exit(127);
    }
    int status;
    while (waitpid(child, &status, 0) == -1) {
        if (errno != EINTR) throw Failure("processing_error", "Cannot wait for CLI worker.");
    }
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0)
        throw Failure("processing_error", "Legacy worker failed; see stderr for diagnostics.");
}
void publish(const fs::path& source, const fs::path& destination) {
    // Write a sibling temporary first, then atomically link without replacing any entry.
    std::string pattern = destination.string() + ".tmp.XXXXXX";
    std::vector<char> name(pattern.begin(), pattern.end());
    name.push_back('\0');
    const int fd = mkstemp(name.data());
    if (fd == -1) throw Failure("processing_error", "Cannot create publication temporary file.");
    close(fd);
    const fs::path temporary(name.data());
    try {
        fs::copy_file(source, temporary, fs::copy_options::overwrite_existing);
        if (link(temporary.c_str(), destination.c_str()) != 0) {
            if (errno == EEXIST) throw Failure("output_exists", "Output already exists.");
            throw Failure("processing_error", "Cannot atomically publish output.");
        }
        fs::remove(temporary);
    } catch (...) {
        std::error_code ignored;
        fs::remove(temporary, ignored);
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
    if (op == "process_pdf") allowed = {"workers"};
    if (op == "contrast_pdf") allowed = {"threshold"};
    if (op == "denoise_pdf") allowed = {"maxArea", "threshold"};
    if (op == "text_layer_pdf") allowed = {"languages"};
    for (const auto& item : options.items()) {
        require(allowed.count(item.key()), "Unknown option for " + op + ": " + item.key());
        if (item.key() == "languages") {
            require(item.value().is_string(), "languages must be a string.");
            require(std::regex_match(item.value().get<std::string>(),
                                     std::regex("[A-Za-z0-9_]+(\\+[A-Za-z0-9_]+)*")),
                    "languages must contain language identifiers separated by '+'.");
        } else {
            const int minimum = item.key() == "threshold" && op == "contrast_pdf" ? 0 : 1;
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
    if (op == "extract_codes") {
        const auto data = read_json(input, "invalid_input");
        if (!data.is_array()) throw Failure("invalid_input", "Code input must be a table array.");
    }
    if (!output.empty() && occupied(output))
        throw Failure("output_exists", "Output already exists.");
    // Atomically claim this workspace. Never reuse stale artifacts or overwrite staged input.
    if (!fs::create_directory(workspace / ".cli-protocol"))
        throw Failure("invalid_request", "workspace has already been used by the protocol.");
    require(!occupied(workspace / "input") && !occupied(workspace / "output") &&
                !occupied(workspace / "result.json"),
            "workspace contains reserved paths: input, output or result.json.");
    fs::create_directory(workspace / "input");
    const std::string filename = op == "extract_codes" ? "document.json" : "document.pdf";
    const fs::path staged = fs::path("input") / filename;
    fs::copy_file(input, workspace / staged);
    std::vector<std::string> arguments{staged.string()};
    if (op == "process_pdf") arguments.push_back(std::to_string(options.value("workers", 2)));
    if (op == "contrast_pdf") arguments.push_back(std::to_string(options.value("threshold", 180)));
    if (op == "denoise_pdf") {
        arguments.push_back(std::to_string(options.value("maxArea", 4)));
        arguments.push_back(std::to_string(options.value("threshold", 245)));
    }
    if (op == "text_layer_pdf")
        arguments.push_back(options.value("languages", std::string("rus+eng")));
    run_legacy(fs::canonical("/proc/self/exe"), workspace, arguments, op == "process_pdf");
    Json response{{"protocolVersion", 1}, {"status", "ok"}, {"artifacts", Json::object()}};
    const std::map<std::string, std::string> directories{
        {"contrast_pdf", "contrast_docs"},
        {"denoise_pdf", "denoise_docs"},
        {"rotate_pdf", "rotated_docs"},
        {"red_lines_pdf", "red_lines"},
        {"detect_tables_pdf", "detect_tables_docs"},
        {"text_layer_pdf", "text_layer_docs"},
        {"tables_to_json", "json_docs"},
        {"extract_codes", "codes"}};
    fs::path result;
    if (op == "process_pdf_debug") {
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
        result = op == "process_pdf"
                     ? workspace / "result.json"
                     : workspace / "output" / directories.at(op) /
                           ((op == "tables_to_json" || op == "extract_codes") ? "document.json"
                                                                              : filename);
        if (op == "detect_tables_pdf") {
            response["hasTables"] = fs::is_regular_file(result);
            if (!response["hasTables"].get<bool>()) result.clear();
        }
        if (!result.empty()) {
            if (!fs::is_regular_file(result))
                throw Failure("processing_error", "Expected output is missing.");
            response["artifacts"]["output"] = result.string();
            if (op == "process_pdf" || op == "tables_to_json" || op == "extract_codes") {
                response["data"] = read_json(result, "processing_error");
                if (!response["data"].is_array())
                    throw Failure("processing_error", "Expected an output array.");
                if (op != "extract_codes") response["hasTables"] = !response["data"].empty();
            }
        }
    }
    if (!output.empty() && !result.empty()) {
        publish(result, output);
        response["artifacts"][op == "process_pdf_debug" ? "json" : "output"] = output.string();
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
    std::cout << response.dump(-1, ' ', false, Json::error_handler_t::replace) << '\n';
    return status;
}
} // namespace parsing::cli
