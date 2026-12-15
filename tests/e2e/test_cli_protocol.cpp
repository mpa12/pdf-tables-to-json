#include "support/working_directory.h"
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>
#include <cairo/cairo-pdf.h>
#include <cerrno>
#include <filesystem>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <vector>
#include <sys/wait.h>
#include <fcntl.h>
#include <unistd.h>

namespace fs = std::filesystem;
using Json = nlohmann::json;

namespace {
void fixture(const fs::path& pdf, bool table) {
    const std::unique_ptr<cairo_surface_t, decltype(&cairo_surface_destroy)> surface(
        cairo_pdf_surface_create(pdf.c_str(), table ? 600 : 144, table ? 400 : 144),
        cairo_surface_destroy);
    const std::unique_ptr<cairo_t, decltype(&cairo_destroy)> context(cairo_create(surface.get()),
                                                                     cairo_destroy);
    cairo_set_source_rgb(context.get(), 1, 1, 1);
    cairo_paint(context.get());
    if (table) {
        cairo_set_source_rgb(context.get(), 0, 0, 0);
        cairo_select_font_face(context.get(), "DejaVu Sans", CAIRO_FONT_SLANT_NORMAL,
                               CAIRO_FONT_WEIGHT_NORMAL);
        cairo_set_font_size(context.get(), 16);
        cairo_move_to(context.get(), 150, 210);
        cairo_show_text(context.get(), "FIRST");
        cairo_set_line_width(context.get(), 1);
        cairo_rectangle(context.get(), 50, 50, 500, 300);
        cairo_stroke(context.get());
    }
    cairo_show_page(context.get());
    ASSERT_EQ(cairo_status(context.get()), CAIRO_STATUS_SUCCESS);
    cairo_surface_finish(surface.get());
    ASSERT_EQ(cairo_surface_status(surface.get()), CAIRO_STATUS_SUCCESS);
}

class CliProtocol : public testing::Test {
  protected:
    void SetUp() override { ASSERT_NO_FATAL_FAILURE(fixture(pdf, false)); }

    Json request(const fs::path& input) {
        const auto workspace = root / ("workspace-" + std::to_string(++sequence));
        fs::create_directory(workspace);
        return Json{{"protocolVersion", 1},
                    {"input", input.string()},
                    {"workspace", workspace.string()},
                    {"options", Json::object()}};
    }

    void invoke(const std::string& op, const Json& req, const std::string& expected,
                Json& response) {
        SCOPED_TRACE(op);
        const auto file = root / "request.json", out = root / "stdout", err = root / "stderr";
        {
            std::ofstream stream(file);
            stream << req.dump();
            ASSERT_TRUE(stream.good());
        }
        const auto executable = fs::path(PARSING_TEST_BINARY_DIR) / op;
        const pid_t pid = fork();
        ASSERT_NE(pid, -1) << "fork failed";
        if (pid == 0) {
            int fd = open(out.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
            if (fd < 0 || dup2(fd, STDOUT_FILENO) < 0) _exit(126);
            close(fd);
            fd = open(err.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
            if (fd < 0 || dup2(fd, STDERR_FILENO) < 0) _exit(126);
            close(fd);
            execl(executable.c_str(), op.c_str(), "--request-json", file.c_str(), nullptr);
            _exit(127);
        }
        int status = 0;
        pid_t waited;
        do {
            waited = waitpid(pid, &status, 0);
        } while (waited == -1 && errno == EINTR);
        ASSERT_EQ(waited, pid) << "worker did not exit";
        ASSERT_TRUE(WIFEXITED(status));
        std::ifstream stream(out);
        ASSERT_TRUE(stream.good());
        // Rejects trailing diagnostics or multiple JSON values.
        ASSERT_NO_THROW(response = Json::parse(stream));
        ASSERT_TRUE(response.is_object());
        EXPECT_EQ(response.at("protocolVersion"), 1);
        if (expected.empty()) {
            EXPECT_EQ(WEXITSTATUS(status), 0);
            ASSERT_EQ(response.at("status"), "ok");
            ASSERT_TRUE(response.at("artifacts").is_object());
            for (const auto& item : response.at("artifacts").items()) {
                ASSERT_TRUE(item.value().is_string());
                const fs::path artifact = item.value().get<std::string>();
                EXPECT_TRUE(artifact.is_absolute()) << artifact;
                EXPECT_TRUE(fs::is_regular_file(artifact)) << artifact;
            }
        } else {
            EXPECT_NE(WEXITSTATUS(status), 0);
            ASSERT_EQ(response.at("status"), "error");
            EXPECT_EQ(response.at("error").at("code"), expected);
        }
    }

    test_support::WorkingDirectory directory;
    const fs::path root = fs::current_path();
    const fs::path pdf = root / "input with spaces; safe.pdf";
    int sequence = 0;
};

class CliProtocolOperation : public CliProtocol, public testing::WithParamInterface<const char*> {};

TEST_P(CliProtocolOperation, BlankInputAndRequestValidation) {
    const std::string op = GetParam();
    auto req = request(pdf);
    if (op == "text_layer_pdf") req["options"]["languages"] = "eng";
    Json response;
    ASSERT_NO_FATAL_FAILURE(invoke(op, req, "", response));
    if (op == "process_pdf" || op == "tables_to_json") EXPECT_EQ(response["data"], Json::array());
    if (op == "detect_tables_pdf") {
        EXPECT_EQ(response["hasTables"], false);
        EXPECT_TRUE(response["artifacts"].empty());
    }
    if (op == "process_pdf_debug") {
        EXPECT_EQ(response["data"], Json::array());
        EXPECT_EQ(response["hasTables"], false);
        EXPECT_EQ(response["artifacts"].size(), 3U);
    }
    ASSERT_NO_FATAL_FAILURE(invoke(op, req, "invalid_request", response)); // Single-use workspace.
    req = request(pdf);
    req["options"]["unknown"] = 1;
    ASSERT_NO_FATAL_FAILURE(invoke(op, req, "invalid_request", response));
    req = request(pdf);
    req["protocolVersion"] = 2;
    ASSERT_NO_FATAL_FAILURE(invoke(op, req, "invalid_request", response));
    req = request(root / "missing.pdf");
    ASSERT_NO_FATAL_FAILURE(invoke(op, req, "invalid_input", response));
}

INSTANTIATE_TEST_SUITE_P(AllTools, CliProtocolOperation,
                         testing::Values("contrast_pdf", "denoise_pdf", "rotate_pdf",
                                         "red_lines_pdf", "detect_tables_pdf", "text_layer_pdf",
                                         "tables_to_json", "process_pdf", "process_pdf_debug"));

TEST_F(CliProtocol, RejectsInvalidWorkers) {
    for (const auto& value : std::vector<Json>{0, 33, true, "2", 1.5}) {
        SCOPED_TRACE(value.dump());
        auto req = request(pdf);
        req["options"]["workers"] = value;
        Json response;
        ASSERT_NO_FATAL_FAILURE(invoke("process_pdf", req, "invalid_request", response));
    }
}

TEST_F(CliProtocol, FastAndDebugPreserveTableData) {
    const auto table_pdf = root / "table.pdf";
    ASSERT_NO_FATAL_FAILURE(fixture(table_pdf, true));
    Json fast;
    ASSERT_NO_FATAL_FAILURE(invoke("process_pdf", request(table_pdf), "", fast));
    const auto expected = Json::parse(R"([{"page": 1, "table": [["FIRST"]]}])");
    EXPECT_EQ(fast["data"], expected);
    Json debug;
    ASSERT_NO_FATAL_FAILURE(invoke("process_pdf_debug", request(table_pdf), "", debug));
    EXPECT_EQ(debug["hasTables"], true);
    EXPECT_EQ(debug["artifacts"].size(), 6U);
    EXPECT_EQ(debug["data"], expected);
}

TEST_F(CliProtocol, PublishesOutputWithoutOverwriting) {
    auto req = request(pdf);
    req["output"] = (root / "published.json").string();
    Json response;
    ASSERT_NO_FATAL_FAILURE(invoke("tables_to_json", req, "", response));
    EXPECT_EQ(response["artifacts"]["output"], req["output"]);
    req = request(pdf);
    req["output"] = (root / "published.json").string();
    ASSERT_NO_FATAL_FAILURE(invoke("tables_to_json", req, "output_exists", response));
}

TEST_F(CliProtocol, ReportsProcessingError) {
    std::ofstream(root / "bad.pdf") << "not a PDF";
    Json response;
    ASSERT_NO_FATAL_FAILURE(
        invoke("contrast_pdf", request(root / "bad.pdf"), "processing_error", response));
}

TEST_F(CliProtocol, RejectsRelativeInputAndArrayOptions) {
    auto req = request(pdf);
    req["input"] = "relative.json";
    Json response;
    ASSERT_NO_FATAL_FAILURE(invoke("tables_to_json", req, "invalid_request", response));
    req = request(pdf);
    req["options"] = Json::array();
    ASSERT_NO_FATAL_FAILURE(invoke("tables_to_json", req, "invalid_request", response));
}
} // namespace
