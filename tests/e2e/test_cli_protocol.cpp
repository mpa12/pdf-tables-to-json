#include "support/pdf_fixture.h"
#include "support/working_directory.h"
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>
#include <cerrno>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <vector>
#include <sys/wait.h>
#include <fcntl.h>
#include <unistd.h>

namespace fs = std::filesystem;
using Json = nlohmann::json;

namespace {

class CliProtocol : public testing::Test {
  protected:
    void SetUp() override { ASSERT_NO_THROW(test_support::create_pdf_fixture(pdf, false)); }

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
    if (op == "pdf_add_text_layer") req["options"]["languages"] = "eng";
    Json response;
    ASSERT_NO_FATAL_FAILURE(invoke(op, req, "", response));
    if (op == "pdf_extract_tables" || op == "pdf_extract_tables_from_text_layer")
        EXPECT_EQ(response["data"], Json::array());
    if (op == "pdf_filter_table_pages") {
        EXPECT_EQ(response["hasTables"], false);
        EXPECT_TRUE(response["artifacts"].empty());
    }
    if (op == "pdf_extract_tables_debug") {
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
                         testing::Values("pdf_enhance_contrast", "pdf_denoise", "pdf_deskew",
                                         "pdf_highlight_lines", "pdf_filter_table_pages",
                                         "pdf_add_text_layer",
                                         "pdf_extract_tables_from_text_layer", "pdf_extract_tables",
                                         "pdf_extract_tables_debug"));

TEST_F(CliProtocol, RejectsInvalidWorkers) {
    for (const auto& value : std::vector<Json>{0, 33, true, "2", 1.5}) {
        SCOPED_TRACE(value.dump());
        auto req = request(pdf);
        req["options"]["workers"] = value;
        Json response;
        ASSERT_NO_FATAL_FAILURE(invoke("pdf_extract_tables", req, "invalid_request", response));
    }
}

TEST_F(CliProtocol, FastAndDebugPreserveTableData) {
    const auto table_pdf = root / "table.pdf";
    ASSERT_NO_THROW(test_support::create_pdf_fixture(table_pdf, true));
    Json fast;
    ASSERT_NO_FATAL_FAILURE(invoke("pdf_extract_tables", request(table_pdf), "", fast));
    const auto expected = Json::parse(R"([{"page": 1, "table": [["FIRST"]]}])");
    EXPECT_EQ(fast["data"], expected);
    Json debug;
    ASSERT_NO_FATAL_FAILURE(invoke("pdf_extract_tables_debug", request(table_pdf), "", debug));
    EXPECT_EQ(debug["hasTables"], true);
    EXPECT_EQ(debug["artifacts"].size(), 6U);
    EXPECT_EQ(debug["data"], expected);
}

TEST_F(CliProtocol, PublishesOutputWithoutOverwriting) {
    auto req = request(pdf);
    req["output"] = (root / "published.json").string();
    Json response;
    ASSERT_NO_FATAL_FAILURE(invoke("pdf_extract_tables_from_text_layer", req, "", response));
    EXPECT_EQ(response["artifacts"]["output"], req["output"]);
    req = request(pdf);
    req["output"] = (root / "published.json").string();
    ASSERT_NO_FATAL_FAILURE(
        invoke("pdf_extract_tables_from_text_layer", req, "output_exists", response));
}

TEST_F(CliProtocol, ReportsProcessingError) {
    std::ofstream(root / "bad.pdf") << "not a PDF";
    Json response;
    ASSERT_NO_FATAL_FAILURE(
        invoke("pdf_enhance_contrast", request(root / "bad.pdf"), "processing_error", response));
}

TEST_F(CliProtocol, RejectsRelativeInputAndArrayOptions) {
    auto req = request(pdf);
    req["input"] = "relative.json";
    Json response;
    ASSERT_NO_FATAL_FAILURE(
        invoke("pdf_extract_tables_from_text_layer", req, "invalid_request", response));
    req = request(pdf);
    req["options"] = Json::array();
    ASSERT_NO_FATAL_FAILURE(
        invoke("pdf_extract_tables_from_text_layer", req, "invalid_request", response));
}
} // namespace
