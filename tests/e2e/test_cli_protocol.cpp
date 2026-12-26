#include "support/pdf_fixture.h"
#include "support/working_directory.h"
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>
#include <cerrno>
#include <filesystem>
#include <fstream>
#include <iterator>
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

    void run_cli(const std::string& op, const std::vector<std::string>& args,
                 bool fail_stdout = false) {
        const auto out = root / "stdout", err = root / "stderr";
        std::vector<char*> argv{const_cast<char*>(op.c_str())};
        for (const auto& arg : args) argv.push_back(const_cast<char*>(arg.c_str()));
        argv.push_back(nullptr);
        const auto executable = fs::path(PARSING_TEST_BINARY_DIR) / op;
        const pid_t pid = fork();
        ASSERT_NE(pid, -1) << "fork failed";
        if (pid == 0) {
            int fd = fail_stdout ? open("/dev/full", O_WRONLY)
                                 : open(out.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
            if (fd < 0 || dup2(fd, STDOUT_FILENO) < 0) _exit(126);
            close(fd);
            fd = open(err.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
            if (fd < 0 || dup2(fd, STDERR_FILENO) < 0) _exit(126);
            close(fd);
            if (close(STDIN_FILENO) < 0 && errno != EBADF) _exit(126);
            execv(executable.c_str(), argv.data());
            _exit(127);
        }
        int status = 0;
        pid_t waited;
        do {
            waited = waitpid(pid, &status, 0);
        } while (waited == -1 && errno == EINTR);
        ASSERT_EQ(waited, pid) << "worker did not exit";
        ASSERT_TRUE(WIFEXITED(status));
        exit_code = WEXITSTATUS(status);
        std::ifstream diagnostics(err);
        ASSERT_TRUE(diagnostics);
        if (!fail_stdout) {
            std::ifstream output(out);
            ASSERT_TRUE(output);
            stdout_text.assign(std::istreambuf_iterator<char>(output), {});
        }
        stderr_text.assign(std::istreambuf_iterator<char>(diagnostics), {});
    }

    void invoke(const std::string& op, const Json& req, const std::string& expected,
                Json& response) {
        SCOPED_TRACE(op);
        const auto file = root / "request.json";
        {
            std::ofstream stream(file);
            stream << req.dump();
            ASSERT_TRUE(stream.good());
        }
        ASSERT_NO_FATAL_FAILURE(run_cli(op, {"--request-json", file.string()}));
        // Rejects trailing diagnostics or multiple JSON values.
        ASSERT_NO_THROW(response = Json::parse(stdout_text));
        ASSERT_TRUE(response.is_object());
        EXPECT_EQ(response.at("protocolVersion"), 1);
        if (expected.empty()) {
            EXPECT_EQ(exit_code, 0);
            ASSERT_EQ(response.at("status"), "ok");
            ASSERT_TRUE(response.at("artifacts").is_object());
            for (const auto& item : response.at("artifacts").items()) {
                ASSERT_TRUE(item.value().is_string());
                const fs::path artifact = item.value().get<std::string>();
                EXPECT_TRUE(artifact.is_absolute()) << artifact;
                EXPECT_TRUE(fs::is_regular_file(artifact)) << artifact;
            }
        } else {
            EXPECT_NE(exit_code, 0);
            ASSERT_EQ(response.at("status"), "error");
            EXPECT_EQ(response.at("error").at("code"), expected);
        }
    }

    test_support::WorkingDirectory directory;
    const fs::path root = fs::current_path();
    const fs::path pdf = root / "input with spaces; safe.pdf";
    int sequence = 0;
    int exit_code = -1;
    std::string stdout_text, stderr_text;
};

class CliProtocolOperation : public CliProtocol, public testing::WithParamInterface<const char*> {};

TEST_P(CliProtocolOperation, BlankInputAndRequestValidation) {
    const std::string op = GetParam();
    auto req = request(pdf);
    if (op == "pdf_add_text_layer") req["options"]["languages"] = "eng";
    Json response;
    ASSERT_NO_FATAL_FAILURE(invoke(op, req, "", response));
    if (op == "pdf_extract_tables" || op == "pdf_extract_tables_from_text_layer") {
        EXPECT_EQ(response["data"], Json::array());
    }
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
                                         "pdf_add_text_layer", "pdf_extract_tables_from_text_layer",
                                         "pdf_extract_tables", "pdf_extract_tables_debug"));

TEST_F(CliProtocol, FastVersionNeedsNoInput) {
    ASSERT_NO_FATAL_FAILURE(run_cli("pdf_extract_tables", {"--version"}));
    EXPECT_EQ(exit_code, 0);
    EXPECT_EQ(stdout_text, PDF_TOOLS_VERSION "\n");
}

TEST_F(CliProtocol, FastDirectExtractionNeedsNoWorkspace) {
    const auto input = root / "Тест с пробелами; файл.pdf";
    ASSERT_NO_THROW(test_support::create_pdf_fixture(input, true));
    ASSERT_NO_FATAL_FAILURE(run_cli("pdf_extract_tables", {input.string(), "2"}));
    ASSERT_EQ(exit_code, 0) << stderr_text;
    EXPECT_EQ(Json::parse(stdout_text), Json::parse(R"([{"page":1,"table":[["FIRST"]]}])"));
    ASSERT_NO_FATAL_FAILURE(run_cli("pdf_extract_tables", {pdf.filename().string()}));
    ASSERT_EQ(exit_code, 0) << stderr_text;
    EXPECT_EQ(stdout_text, "[]\n");
    EXPECT_FALSE(fs::exists("output"));
}

TEST_F(CliProtocol, FastDirectErrorsNeverLookLikeEmptyResults) {
    std::ofstream("invalid.pdf") << "not a PDF";
    for (const auto& args : std::vector<std::vector<std::string>>{{},
                                                                  {"missing.pdf"},
                                                                  {"invalid.pdf"},
                                                                  {pdf.string(), "0"},
                                                                  {pdf.string(), "33"},
                                                                  {pdf.string(), "2x"}}) {
        SCOPED_TRACE(testing::PrintToString(args));
        ASSERT_NO_FATAL_FAILURE(run_cli("pdf_extract_tables", args));
        EXPECT_EQ(exit_code, args.empty() ? 2 : 1);
        EXPECT_TRUE(stdout_text.empty());
        EXPECT_FALSE(stderr_text.empty());
    }
}

TEST_F(CliProtocol, LateRenderFailureEmitsNoPartialArrayAndOneMachineError) {
    const auto input = root / "failure.pdf";
    ASSERT_NO_THROW(test_support::create_late_render_failure(input));
    for (int workers : {1, 2, 4}) {
        SCOPED_TRACE(workers);
        ASSERT_NO_FATAL_FAILURE(
            run_cli("pdf_extract_tables", {input.string(), std::to_string(workers)}));
        EXPECT_EQ(exit_code, 1);
        EXPECT_TRUE(stdout_text.empty());
        EXPECT_NE(stderr_text.find("raster dimensions"), std::string::npos);

        auto req = request(input);
        req["options"]["workers"] = workers;
        const auto output = root / "unpublished.json";
        req["output"] = output.string();
        Json response;
        ASSERT_NO_FATAL_FAILURE(invoke("pdf_extract_tables", req, "processing_error", response));
        EXPECT_FALSE(response.contains("data"));
        EXPECT_FALSE(response.contains("artifacts"));
        EXPECT_FALSE(fs::exists(output));
        const fs::path workspace = req.at("workspace").get<std::string>();
        EXPECT_EQ(fs::file_size(workspace / "result.json"), 0u);
    }
}

TEST_F(CliProtocol, DirectFastExtractionReportsFailedStdoutFlush) {
    ASSERT_NO_FATAL_FAILURE(run_cli("pdf_extract_tables", {pdf.string()}, true));
    EXPECT_EQ(exit_code, 1);
    EXPECT_NE(stderr_text.find("stdout"), std::string::npos);
}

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

TEST_F(CliProtocol, RejectsDanglingOutputSymlink) {
    const auto output = root / "dangling.json";
    fs::create_symlink("missing", output);
    auto req = request(pdf);
    req["output"] = output.string();
    Json response;
    ASSERT_NO_FATAL_FAILURE(invoke("pdf_extract_tables", req, "output_exists", response));
    EXPECT_EQ(fs::read_symlink(output), "missing");
    EXPECT_FALSE(fs::exists(root / "missing"));
}

TEST_F(CliProtocol, ReportsFailedResponseFlushWithoutRemovingPublishedResult) {
    auto req = request(pdf);
    const auto published = root / "published.json";
    req["output"] = published.string();
    const auto file = root / "request.json";
    std::ofstream(file) << req.dump();
    ASSERT_NO_FATAL_FAILURE(run_cli("pdf_extract_tables", {"--request-json", file.string()}, true));
    EXPECT_EQ(exit_code, 1);
    EXPECT_NE(stderr_text.find("stdout"), std::string::npos);
    EXPECT_EQ(Json::parse(std::ifstream(published)), Json::array());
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
