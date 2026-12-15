#include <nlohmann/json.hpp>
#include "support/working_directory.h"
#include <cairo/cairo-pdf.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <sys/wait.h>
#include <fcntl.h>
#include <unistd.h>

namespace fs = std::filesystem;
using Json = nlohmann::json;
void check(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}
int main(int argc, char** argv) {
    try {
        check(argc == 2, "binary directory required");
        const fs::path binaries = fs::absolute(argv[1]);
        test_support::WorkingDirectory directory;
        const fs::path root = fs::current_path();
        const fs::path pdf = root / "input with spaces; safe.pdf";
        cairo_surface_t* surface = cairo_pdf_surface_create(pdf.c_str(), 144, 144);
        cairo_t* context = cairo_create(surface);
        cairo_set_source_rgb(context, 1, 1, 1);
        cairo_paint(context);
        cairo_show_page(context);
        cairo_destroy(context);
        cairo_surface_destroy(surface);
        const auto json = root / "tables.json";
        std::ofstream(json) << "[]";
        int sequence = 0;
        auto request = [&](const fs::path& input) {
            auto workspace = root / ("workspace-" + std::to_string(++sequence));
            fs::create_directory(workspace);
            return Json{{"protocolVersion", 1},
                        {"input", input.string()},
                        {"workspace", workspace.string()},
                        {"options", Json::object()}};
        };
        auto invoke = [&](const std::string& op, const Json& req, const std::string& expected) {
            const auto file = root / "request.json", out = root / "stdout", err = root / "stderr";
            std::ofstream(file) << req.dump();
            pid_t pid = fork();
            check(pid != -1, "fork failed");
            if (pid == 0) {
                int fd = open(out.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
                dup2(fd, STDOUT_FILENO);
                close(fd);
                fd = open(err.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
                dup2(fd, STDERR_FILENO);
                close(fd);
                execl((binaries / op).c_str(), op.c_str(), "--request-json", file.c_str(), nullptr);
                _exit(127);
            }
            int status = 0;
            check(waitpid(pid, &status, 0) == pid && WIFEXITED(status), "worker did not exit");
            std::ifstream stream(out);
            const auto response =
                Json::parse(stream); // Rejects trailing diagnostics or multiple JSON values.
            check(response.at("protocolVersion") == 1, "wrong response version");
            if (expected.empty()) {
                check(WEXITSTATUS(status) == 0 && response.at("status") == "ok",
                      "expected successful response");
                check(response.at("artifacts").is_object(), "artifacts must be an object");
                for (auto& item : response.at("artifacts").items())
                    check(fs::path(item.value().get<std::string>()).is_absolute() &&
                              fs::is_regular_file(item.value().get<std::string>()),
                          "invalid artifact");
            } else {
                check(WEXITSTATUS(status) != 0 && response.at("status") == "error",
                      "expected error response");
                check(response.at("error").at("code") == expected, "wrong error code");
            }
            return response;
        };
        for (const std::string op : {"contrast_pdf", "denoise_pdf", "rotate_pdf", "red_lines_pdf",
                                     "detect_tables_pdf", "text_layer_pdf", "tables_to_json",
                                     "extract_codes", "process_pdf", "process_pdf_debug"}) {
            auto req = request(op == "extract_codes" ? json : pdf);
            if (op == "text_layer_pdf") req["options"]["languages"] = "eng";
            const auto response = invoke(op, req, "");
            if (op == "process_pdf" || op == "tables_to_json" || op == "extract_codes")
                check(response["data"] == Json::array(), "expected decoded array");
            if (op == "detect_tables_pdf")
                check(response["hasTables"] == false && response["artifacts"].empty(),
                      "no-table contract failed");
            if (op == "process_pdf_debug")
                check(response["data"] == Json::array() && response["hasTables"] == false &&
                          response["artifacts"].size() == 3,
                      "debug no-table stages failed");
            invoke(op, req, "invalid_request"); // Workspace cannot be reused.
            req = request(pdf);
            req["options"]["unknown"] = 1;
            invoke(op, req, "invalid_request");
            req = request(pdf);
            req["protocolVersion"] = 2;
            invoke(op, req, "invalid_request");
            req = request(root / "missing.pdf");
            invoke(op, req, "invalid_input");
        }
        for (const auto& value : std::vector<Json>{0, 33, true, "2", 1.5}) {
            auto req = request(pdf);
            req["options"]["workers"] = value;
            invoke("process_pdf", req, "invalid_request");
        }
        const auto table_pdf = root / "table.pdf";
        surface = cairo_pdf_surface_create(table_pdf.c_str(), 600, 400);
        context = cairo_create(surface);
        cairo_set_source_rgb(context, 1, 1, 1);
        cairo_paint(context);
        cairo_set_source_rgb(context, 0, 0, 0);
        cairo_select_font_face(context, "DejaVu Sans", CAIRO_FONT_SLANT_NORMAL,
                               CAIRO_FONT_WEIGHT_NORMAL);
        cairo_set_font_size(context, 16);
        cairo_move_to(context, 150, 210);
        cairo_show_text(context, "FIRST");
        cairo_set_line_width(context, 1);
        cairo_rectangle(context, 50, 50, 500, 300);
        cairo_stroke(context);
        cairo_show_page(context);
        cairo_destroy(context);
        cairo_surface_destroy(surface);
        const auto fast = invoke("process_pdf", request(table_pdf), "");
        const auto expected = Json::parse(R"([{"page": 1, "table": [["FIRST"]]}])");
        check(fast["data"] == expected, "process stdout table was lost");
        const auto debug = invoke("process_pdf_debug", request(table_pdf), "");
        check(debug["hasTables"] == true && debug["artifacts"].size() == 6 &&
                  debug["data"] == expected,
              "debug full stage contract failed");
        auto req = request(json);
        req["output"] = (root / "published.json").string();
        const auto published = invoke("extract_codes", req, "");
        check(published["artifacts"]["output"] == req["output"], "output path not published");
        req = request(json);
        req["output"] = (root / "published.json").string();
        invoke("extract_codes", req, "output_exists");
        std::ofstream(root / "bad.pdf") << "not a PDF";
        req = request(root / "bad.pdf");
        invoke("contrast_pdf", req, "processing_error");
        req = request(json);
        req["input"] = "relative.json";
        invoke("extract_codes", req, "invalid_request");
        req = request(json);
        req["options"] = Json::array();
        invoke("extract_codes", req, "invalid_request");
        std::cout << "Protocol tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
