#include "pipeline/pdf_extract_tables.h"
#include "support/pdf_fixture.h"
#include <sstream>
#include "pdf/render.h"
#include "pdf/raster_writer.h"
#include <gmock/gmock.h>
#include "support/working_directory.h"
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cerrno>
#include <csignal>
#include <sys/resource.h>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <utility>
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
                 bool fail_stdout = false, rlim_t file_limit = RLIM_INFINITY) {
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
            if (file_limit != RLIM_INFINITY) {
                const rlimit limit{file_limit, file_limit};
                if (std::signal(SIGXFSZ, SIG_IGN) == SIG_ERR ||
                    setrlimit(RLIMIT_FSIZE, &limit) != 0)
                    _exit(126);
            }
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
    if (op == "pdf_extract_tables_debug") req["output"] = (root / "empty.json").string();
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
        EXPECT_EQ(response["artifacts"]["json"], req["output"]);
        EXPECT_EQ(Json::parse(std::ifstream(root / "empty.json")), Json::array());
        req.erase("output");
    }
    ASSERT_NO_FATAL_FAILURE(invoke(op, req, "invalid_request", response)); // Single-use workspace.
    req = request(pdf);
    req["options"]["unknown"] = 1;
    ASSERT_NO_FATAL_FAILURE(invoke(op, req, "invalid_request", response));
    if (op != "pdf_extract_tables") {
        req = request(pdf);
        if (op == "pdf_extract_tables_debug")
            req["options"]["workers"] = 1;
        else
            req["options"]["textMode"] = "native";
        ASSERT_NO_FATAL_FAILURE(invoke(op, req, "invalid_request", response));
    }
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

TEST_F(CliProtocol, TextModesMatchCoreFastTraceAndProtocol) {
    using namespace parsing::process_pdf;
    const auto input = root / "mixed text.pdf";
    test_support::create_mixed_text_fixture(input);
    for (const auto mode : {TextMode::automatic, TextMode::native}) {
        const bool native = mode == TextMode::native;
        const std::string option = native ? "native" : "auto";
        SCOPED_TRACE(option);
        std::ostringstream core;
        write_result(core, process_pdf(input, 1, mode));
        const auto expected =
            Json::parse(native ? R"([{"page":1,"table":[["001-O0","",""]]}])"
                               : R"([{"page":1,"table":[["001-O0","12345",""]]}])");
        ASSERT_EQ(Json::parse(core.str()), expected);
        const auto relative = input.filename().string();
        for (const auto& args :
             std::vector<std::vector<std::string>>{{relative, "--text-mode", option},
                                                   {input.string(), "32", "--text-mode", option}}) {
            ASSERT_NO_FATAL_FAILURE(run_cli("pdf_extract_tables", args));
            ASSERT_EQ(exit_code, 0) << stderr_text;
            EXPECT_EQ(stdout_text, core.str());
        }
        const auto run = fs::path("output/debug") / input.stem();
        if (!native) {
            ASSERT_NO_FATAL_FAILURE(run_cli("pdf_extract_tables", {relative}));
            ASSERT_EQ(exit_code, 0) << stderr_text;
            EXPECT_EQ(stdout_text, core.str());
            ASSERT_NO_FATAL_FAILURE(run_cli("pdf_extract_tables_debug", {relative}));
            ASSERT_EQ(exit_code, 0) << stderr_text;
            EXPECT_EQ(Json::parse(std::ifstream(run / "20_result.json")), expected);
            fs::rename(run, run.parent_path() / "default");
        }

        ASSERT_NO_FATAL_FAILURE(
            run_cli("pdf_extract_tables_debug", {relative, "--text-mode", option}));
        ASSERT_EQ(exit_code, 0) << stderr_text;
        EXPECT_TRUE(stdout_text.empty());
        EXPECT_EQ(Json::parse(std::ifstream(run / "20_result.json")), expected);
        const auto report = Json::parse(std::ifstream(run / "report.json"));
        EXPECT_EQ(report.at("pages").at(0).at("textMode"), native ? "native" : "automatic");
        EXPECT_EQ(report.at("ocrCells"), native ? 0 : 1);
        fs::rename(run, run.parent_path() / option);

        auto debug_req = request(input);
        debug_req["options"]["textMode"] = option;
        Json debug;
        ASSERT_NO_FATAL_FAILURE(invoke("pdf_extract_tables_debug", debug_req, "", debug));
        EXPECT_EQ(debug.at("data"), expected);
        const auto report_path = debug.at("artifacts").at("report").get<std::string>();
        EXPECT_EQ(Json::parse(std::ifstream(report_path)).at("pages").at(0).at("textMode"),
                  native ? "native" : "automatic");

        for (bool with_workers : {false, true}) {
            auto req = request(input);
            req["options"]["textMode"] = option;
            if (with_workers) req["options"]["workers"] = 1;
            Json response;
            ASSERT_NO_FATAL_FAILURE(invoke("pdf_extract_tables", req, "", response));
            EXPECT_EQ(response.at("data"), expected);
            EXPECT_EQ(response.at("hasTables"), true);
            const fs::path workspace = req.at("workspace").get<std::string>();
            EXPECT_EQ(Json::parse(std::ifstream(workspace / "result.json")), expected);
        }
        if (!native) {
            Json response;
            ASSERT_NO_FATAL_FAILURE(invoke("pdf_extract_tables", request(input), "", response));
            EXPECT_EQ(response.at("data"), expected);
        }
    }
}

TEST_F(CliProtocol, TextModeRejectsMalformedArguments) {
    const auto input = pdf.filename().string();
    for (const auto* op : {"pdf_extract_tables", "pdf_extract_tables_debug"}) {
        SCOPED_TRACE(op);
        for (const auto& args : std::vector<std::vector<std::string>>{
                 {input, "--text-mode"},
                 {input, "--text-mode", ""},
                 {input, "--text-mode=auto"},
                 {input, "--text-mode", "ocr"},
                 {input, "--text-mode", "Native"},
                 {input, "--text-mode", "auto "},
                 {input, "--text-mode", "native", "1"},
                 {input, "--text-mode", "auto", "--text-mode", "native"},
                 {input, "--wrong", "auto"},
                 {"--text-mode", "auto", input}}) {
            SCOPED_TRACE(testing::PrintToString(args));
            ASSERT_NO_FATAL_FAILURE(run_cli(op, args));
            EXPECT_NE(exit_code, 0);
            EXPECT_TRUE(stdout_text.empty());
            EXPECT_FALSE(stderr_text.empty());
        }
    }
    ASSERT_NO_FATAL_FAILURE(run_cli("pdf_extract_tables_debug", {"--legacy", input}));
    EXPECT_EQ(exit_code, 2);
    ASSERT_NO_FATAL_FAILURE(
        run_cli("pdf_extract_tables_debug", {pdf.string(), "--text-mode", "auto"}));
    EXPECT_EQ(exit_code, 1);
    EXPECT_FALSE(fs::exists("output"));
    for (const auto* workers : {"0", "33", "2x"}) {
        ASSERT_NO_FATAL_FAILURE(
            run_cli("pdf_extract_tables", {input, workers, "--text-mode", "native"}));
        EXPECT_EQ(exit_code, 1);
        EXPECT_TRUE(stdout_text.empty());
    }
}

TEST_F(CliProtocol, TextModeRequiresExactProtocolStringsBeforeClaimingWorkspace) {
    for (const auto& value :
         std::vector<Json>{nullptr, 1, true, Json::array(), Json::object(), "", "ocr", "automatic",
                           "NATIVE", " auto", std::string("auto\0x", 6)}) {
        SCOPED_TRACE(value.dump());
        auto req = request(pdf);
        req["options"]["textMode"] = value;
        Json response;
        ASSERT_NO_FATAL_FAILURE(invoke("pdf_extract_tables", req, "invalid_request", response));
        EXPECT_TRUE(fs::is_empty(req.at("workspace").get<std::string>()));
    }
}

TEST_F(CliProtocol, NativeEmptyResultPreservesPublicationAndTraceConflicts) {
    const auto name = pdf.filename().string();
    ASSERT_NO_FATAL_FAILURE(run_cli("pdf_extract_tables", {name, "--text-mode", "native"}));
    ASSERT_EQ(exit_code, 0) << stderr_text;
    EXPECT_EQ(stdout_text, "[]\n");
    const auto output = root / "empty.json";
    auto req = request(pdf);
    req["options"]["textMode"] = "native";
    req["output"] = output.string();
    Json response;
    ASSERT_NO_FATAL_FAILURE(invoke("pdf_extract_tables", req, "", response));
    EXPECT_EQ(response.at("data"), Json::array());
    EXPECT_EQ(response.at("hasTables"), false);
    EXPECT_EQ(response.at("artifacts").at("output"), output.string());
    req["workspace"] = request(pdf).at("workspace");
    ASSERT_NO_FATAL_FAILURE(invoke("pdf_extract_tables", req, "output_exists", response));
    EXPECT_EQ(Json::parse(std::ifstream(output)), Json::array());
    ASSERT_NO_FATAL_FAILURE(run_cli("pdf_extract_tables_debug", {name, "--text-mode", "native"}));
    ASSERT_EQ(exit_code, 0) << stderr_text;
    ASSERT_NO_FATAL_FAILURE(run_cli("pdf_extract_tables_debug", {name, "--text-mode", "auto"}));
    EXPECT_EQ(exit_code, 1);
    const auto run = fs::path("output/debug") / pdf.stem();
    EXPECT_EQ(Json::parse(std::ifstream(run / "20_result.json")), Json::array());
    EXPECT_EQ(Json::parse(std::ifstream(run / "report.json")).at("pages").at(0).at("textMode"),
              "native");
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
    for (const auto& [workers, native] :
         std::vector<std::pair<int, bool>>{{1, false}, {2, false}, {4, false}, {1, true}}) {
        SCOPED_TRACE(workers);
        SCOPED_TRACE(native);
        std::vector<std::string> args{input.string(), std::to_string(workers)};
        auto req = request(input);
        req["options"]["workers"] = workers;
        if (native) {
            args.insert(args.end(), {"--text-mode", "native"});
            req["options"]["textMode"] = "native";
        }
        ASSERT_NO_FATAL_FAILURE(run_cli("pdf_extract_tables", args));
        EXPECT_EQ(exit_code, 1);
        EXPECT_TRUE(stdout_text.empty());
        EXPECT_NE(stderr_text.find("raster dimensions"), std::string::npos);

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

TEST_F(CliProtocol, DebugWritesTraceEvenWithoutTables) {
    const auto name = pdf.filename();
    const auto run = fs::path("output/debug") / name.stem();
    ASSERT_NO_FATAL_FAILURE(run_cli("pdf_extract_tables_debug", {name.string()}));
    ASSERT_EQ(exit_code, 0) << stderr_text;
    for (const auto* stage : {"01_grayscale.pdf",
                              "01a_detected_artifacts.pdf",
                              "01b_artifact_mask.pdf",
                              "01c_corrected_grayscale.pdf",
                              "02_binary.pdf",
                              "03_adaptive_binary.pdf",
                              "04_denoised.pdf",
                              "05_deskew.pdf",
                              "06_detected_lines.pdf",
                              "07_repaired_lines.pdf",
                              "08_detected_tables.pdf",
                              "09_table_rows.pdf",
                              "10_table_columns.pdf",
                              "11_table_cells.pdf",
                              "12_removed_borders.pdf",
                              "13_cleaned.pdf",
                              "14_text_source.pdf",
                              "15_ocr_regions.pdf",
                              "15a_artifact_ocr_regions.pdf",
                              "16_ocr_result.pdf",
                              "17_ocr_confidence.pdf",
                              "18_ocr_retries.pdf",
                              "19_final_result.pdf"}) {
        ASSERT_TRUE(fs::is_regular_file(run / stage)) << stage;
        EXPECT_EQ(parsing::pdf::open_document(run / stage)->pages(), 1);
    }
    EXPECT_TRUE(stdout_text.empty());
    std::ifstream blank(run / "20_result.json", std::ios::binary);
    EXPECT_EQ(std::string(std::istreambuf_iterator<char>(blank), {}), "[]\n");
    const auto final = parsing::pdf::open_document(run / "19_final_result.pdf");
    const auto label = parsing::pdf::load_page(*final, 0)->text().to_utf8();
    EXPECT_THAT(std::string(label.begin(), label.end()), testing::HasSubstr("no exported tables"));
    const auto report = Json::parse(std::ifstream(run / "report.json"));
    EXPECT_EQ(report.at("retainedPages"), 0);
    EXPECT_EQ(report.at("exportedTables"), 0);
    EXPECT_EQ(report.at("ocrCalls"), 0);
    EXPECT_EQ(report.at("pages").at(0).at("status"), "rejected");
    EXPECT_EQ(report.at("pages").at(0).at("scanArtifacts"), Json::array());
    EXPECT_FALSE(fs::exists("output/contrast_docs"));
    ASSERT_NO_FATAL_FAILURE(run_cli("pdf_extract_tables_debug", {name.string()}));
    EXPECT_EQ(exit_code, 1);
}

void draw_sheared_frame(cairo_t* cr) {
    cairo_set_line_width(cr, 1);
    cairo_save(cr);
    const cairo_matrix_t shear{1, 0, 0.1, 1, 0, 0};
    cairo_transform(cr, &shear);
    cairo_rectangle(cr, 24, 20, 300, 180);
    cairo_stroke(cr);
    cairo_restore(cr);
    cairo_show_page(cr); // Retained, no rectangular cells.
}

TEST_F(CliProtocol, DebugReportsRetainedPageEvenWithoutExportedCells) {
    using namespace parsing::pdf;
    Surface surface(cairo_pdf_surface_create("frame.pdf", 360, 240), cairo_surface_destroy);
    Context context(cairo_create(surface.get()), cairo_destroy);
    draw_sheared_frame(context.get());
    cairo_surface_finish(surface.get());
    Json debug;
    ASSERT_NO_FATAL_FAILURE(
        invoke("pdf_extract_tables_debug", request(root / "frame.pdf"), "", debug));
    EXPECT_EQ(debug.at("hasTables"), true);
    EXPECT_EQ(debug.at("data"), Json::array());
}

TEST_F(CliProtocol, DetailedDebugMapsPhysicalCellsToFastOutputAndRecordsRetries) {
    using namespace parsing::pdf;
    Surface surface(cairo_pdf_surface_create("demo.pdf", 360, 240), cairo_surface_destroy);
    Context context(cairo_create(surface.get()), cairo_destroy);
    auto* cr = context.get();
    cairo_show_page(cr); // Blank, not retained.
    draw_sheared_frame(cr);
    cairo_rectangle(cr, 15, 15, 330, 210);
    for (int y : {85, 155}) {
        cairo_move_to(cr, y == 85 ? 15 : 125, y);
        cairo_line_to(cr, 345, y);
    }
    for (int x : {125, 235}) {
        cairo_move_to(cr, x, 85);
        cairo_line_to(cr, x, 225);
    }
    cairo_stroke(cr);
    cairo_select_font_face(cr, "DejaVu Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(cr, 18);
    cairo_move_to(cr, 42, 42);
    cairo_show_text(cr, "Итого:");
    cairo_move_to(cr, 42, 68);
    cairo_show_text(cr, "001,2");
    cairo_move_to(cr, 145, 195);
    cairo_show_text(cr, "0042");
    cairo_show_page(cr);
    // Same ambiguous outlined character as the quality corpus.
    cairo_pdf_surface_set_size(surface.get(), 400, 180);
    cairo_set_line_width(cr, 2);
    cairo_rectangle(cr, 20, 40, 360, 100);
    for (int x : {140, 260}) {
        cairo_move_to(cr, x, 40);
        cairo_line_to(cr, x, 140);
    }
    cairo_stroke(cr);
    cairo_set_font_size(cr, 22);
    cairo_move_to(cr, 35, 95);
    cairo_show_text(cr, "0012");
    cairo_set_font_size(cr, 6.72);
    cairo_move_to(cr, 180, 95);
    cairo_text_path(cr, "Ж");
    cairo_fill(cr);
    cairo_show_page(cr);
    cairo_surface_finish(surface.get());
    check_cairo(cairo_surface_status(surface.get()));

    ASSERT_NO_FATAL_FAILURE(run_cli("pdf_extract_tables", {"demo.pdf", "1"}));
    ASSERT_EQ(exit_code, 0) << stderr_text;
    const auto fast = stdout_text;
    EXPECT_FALSE(fs::exists("output"));
    ASSERT_NO_FATAL_FAILURE(run_cli("pdf_extract_tables_debug", {"demo.pdf"}));
    ASSERT_EQ(exit_code, 0) << stderr_text;
    EXPECT_TRUE(stdout_text.empty());
    const fs::path run = "output/debug/demo";
    std::ifstream result_file(run / "20_result.json", std::ios::binary);
    const std::string bytes(std::istreambuf_iterator<char>(result_file), {});
    EXPECT_EQ(bytes, fast);
    const auto result = Json::parse(bytes);
    ASSERT_EQ(result.size(), 2u);
    EXPECT_EQ(result.at(0),
              Json::parse(R"({"page":2,"table":[["Итого:\n001,2"],["","",""],["0042",""]]})"));
    EXPECT_EQ(result.at(1).at("page"), 3);
    size_t files = 0;
    for (const auto& file : fs::directory_iterator(run)) {
        ++files;
        if (file.path().extension() == ".pdf") {
            EXPECT_EQ(open_document(file.path())->pages(), 4);
        }
    }
    EXPECT_EQ(files, 25u);
    const auto doc = open_document(run / "19_final_result.pdf");
    const auto page = load_page(*doc, 2);
    const auto text = page->text().to_utf8();
    const std::string values(text.begin(), text.end());
    for (const auto* word : {"Итого:", "001,2", "0042"})
        EXPECT_THAT(values, testing::HasSubstr(word));
    auto image = Renderer().render(*page, 300, "Cannot render final table");
    const auto pixels = pixel_view(image);
    EXPECT_LT(cv::mean(pixels(cv::Rect(518, 410, 6, 90)))[0], 220);
    EXPECT_GT(cv::mean(pixels(cv::Rect(518, 100, 6, 90)))[0], 250);
    EXPECT_GT(cv::mean(pixels(cv::Rect(150, 642, 100, 7)))[0], 250);
    const auto report = Json::parse(std::ifstream(run / "report.json"));
    EXPECT_EQ(report.at("input"), "demo.pdf");
    EXPECT_EQ(report.at("sourcePages"), 4);
    EXPECT_EQ(report.at("retainedPages"), 3);
    EXPECT_EQ(report.at("exportedTables"), 2);
    EXPECT_EQ(report.at("detectedCells"), 9);
    EXPECT_EQ(report.at("exportedCells"), 9);
    EXPECT_EQ(report.at("skippedCells"), 5);
    EXPECT_EQ(report.at("nativeCells"), 3);
    EXPECT_EQ(report.at("skippedEmpty"), 5);
    EXPECT_EQ(report.at("ocrCells"), 1);
    EXPECT_EQ(report.at("retriedCells"), 1);
    EXPECT_GT(report.at("elapsedMs").get<double>(), 0);
    const auto& pages = report.at("pages");
    ASSERT_EQ(pages.size(), 4u);
    EXPECT_EQ(pages[0].at("retainedPage"), nullptr);
    EXPECT_EQ(pages[1].at("retainedPage"), 1);
    EXPECT_EQ(pages[1].at("status"), "retainedEmpty");
    EXPECT_EQ(pages[2].at("sourcePage"), 3);
    EXPECT_EQ(pages[2].at("retainedPage"), 2);
    EXPECT_EQ(pages[2].at("dpi"), 300);
    const auto& table = pages[2].at("tables").at(0);
    EXPECT_EQ(table.at("id"), "T1");
    EXPECT_EQ(table.at("exportIndex"), 0);
    EXPECT_EQ(table.at("rows"), 3);
    EXPECT_EQ(table.at("columns"), 3);
    EXPECT_EQ(table.at("physicalCells"), 6);
    const auto& cells = table.at("cells");
    EXPECT_EQ(cells.at(0).at("colspan"), 3);
    EXPECT_EQ(cells.at(0).at("finalText"), "Итого:\n001,2");
    EXPECT_EQ(cells.at(0).at("source"), "native");
    EXPECT_EQ(cells.at(0).at("chosenAttempt"), nullptr);
    EXPECT_EQ(cells.at(1).at("rowspan"), 2);
    EXPECT_TRUE(cells.at(1).at("attempts").empty());
    EXPECT_EQ(cells.at(4).at("id"), "R3C2");
    EXPECT_EQ(cells.at(4).at("column"), 2);
    EXPECT_EQ(cells.at(4).at("exportPosition"), Json::array({2, 0}));
    EXPECT_EQ(cells.at(4).at("finalText"), "0042");
    EXPECT_EQ(cells.at(4).at("nativeText"), "0042");
    EXPECT_EQ(cells.at(4).at("coverage"), "reliableNative");
    EXPECT_EQ(cells.at(4).at("coverageReason"), "covered");
    EXPECT_EQ(pages[1].at("textLayer"), nullptr);
    EXPECT_EQ(pages[1].at("coverage"), nullptr);
    EXPECT_EQ(pages[2].at("textSource"), "native");
    EXPECT_EQ(pages[3].at("ocrCells"), 1);
    const auto& retry = pages[3].at("tables").at(0).at("cells").at(1);
    const auto& attempts = retry.at("attempts");
    ASSERT_GE(attempts.size(), 2u);
    EXPECT_EQ(attempts[0].at("preparation"), "cleaned");
    EXPECT_EQ(attempts[0].at("retryReason"), nullptr);
    EXPECT_EQ(attempts[1].at("retryReason"), "doubtful");
    EXPECT_GT(attempts[1].at("crop").at("x"), 550);
    EXPECT_LT(retry.at("chosenAttempt").get<size_t>(), attempts.size());
    EXPECT_EQ(retry.at("finalText"), result[1].at("table").at(0).at(1));
    EXPECT_EQ(report.at("ocrCalls"), attempts.size());
    EXPECT_EQ(report.at("ocrRetries"), attempts.size() - 1);
    const auto& chosen = attempts.at(retry.at("chosenAttempt").get<size_t>());
    const bool changed = chosen.at("preparation") != "cleaned" &&
                         !chosen.at("belowConfidence").get<bool>() && chosen.at("rawText") != "" &&
                         chosen.at("rawText") != attempts[0].at("rawText");
    EXPECT_EQ(report.at("changedRetryCells"), changed ? 1 : 0);
    ASSERT_FALSE(chosen.at("words").empty());
    EXPECT_TRUE(chosen.at("words").at(0).at("confidence").is_number());
    EXPECT_TRUE(chosen.at("displayConfidence").is_number());
}

TEST_F(CliProtocol, PreservesOutlinedNumbersAcrossCleanAndShadowedPages) {
    using namespace parsing::pdf;
    Surface surface(cairo_pdf_surface_create("numbers.pdf", 480, 200), cairo_surface_destroy);
    Context context(cairo_create(surface.get()), cairo_destroy);
    auto* cr = context.get();
    cairo_select_font_face(cr, "DejaVu Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(cr, 18);
    cairo_set_line_width(cr, 1);
    for (bool shadow : {false, true}) {
        if (shadow) {
            // Cross the first digit in both rows and the entire lower text line.
            cairo_set_source_rgb(cr, 0.9, 0.9, 0.9);
            cairo_rectangle(cr, 43, 0, 2, 200);
            cairo_rectangle(cr, 0, 138, 480, 2);
            cairo_fill(cr);
        }
        cairo_set_source_rgb(cr, 0, 0, 0);
        cairo_rectangle(cr, 15, 20, 450, 160);
        cairo_move_to(cr, 15, 100);
        cairo_line_to(cr, 465, 100);
        for (int x : {165, 315}) {
            cairo_move_to(cr, x, 20);
            cairo_line_to(cr, x, 180);
        }
        cairo_stroke(cr);
        const auto outline = [cr](int x, int y, const char* text) {
            cairo_move_to(cr, x, y);
            cairo_text_path(cr, text);
            cairo_fill(cr);
        };
        outline(40, 66, "30");
        outline(190, 66, "123 456");
        outline(40, 146, "80");
        outline(190, 146, "3 000 000");
        outline(340, 146, "-30,50");
        cairo_show_page(cr);
    }
    cairo_surface_finish(surface.get());
    check_cairo(cairo_surface_status(surface.get()));

    const auto rows = Json::parse(R"([["30","123 456",""],["80","3 000 000","-30,50"]])");
    const Json expected = {{{"page", 1}, {"table", rows}}, {{"page", 2}, {"table", rows}}};
    ASSERT_NO_FATAL_FAILURE(run_cli("pdf_extract_tables", {"numbers.pdf", "2"}));
    ASSERT_EQ(exit_code, 0) << stderr_text;
    const auto fast = stdout_text;
    EXPECT_EQ(Json::parse(fast), expected);
    EXPECT_FALSE(fs::exists("output"));
    Json response;
    ASSERT_NO_FATAL_FAILURE(
        invoke("pdf_extract_tables", request(root / "numbers.pdf"), "", response));
    EXPECT_EQ(response.at("data"), expected);
    EXPECT_EQ(response.at("hasTables"), true);
    EXPECT_EQ(response.size(), 5u); // Version, status, artifacts, hasTables and data only.
    ASSERT_EQ(response.at("artifacts").size(), 1u);
    EXPECT_EQ(Json::parse(std::ifstream(response.at("artifacts").at("output").get<std::string>())),
              expected);

    ASSERT_NO_FATAL_FAILURE(run_cli("pdf_extract_tables_debug", {"numbers.pdf"}));
    ASSERT_EQ(exit_code, 0) << stderr_text;
    const fs::path run = "output/debug/numbers";
    std::ifstream result(run / "20_result.json");
    EXPECT_EQ(std::string(std::istreambuf_iterator<char>(result), {}), fast);
    const auto report = Json::parse(std::ifstream(run / "report.json"));
    const auto& pages = report.at("pages");
    ASSERT_EQ(pages.size(), 2u);
    EXPECT_TRUE(pages[0].at("scanArtifacts").empty());
    ASSERT_EQ(pages[1].at("scanArtifacts").size(), 2u);
    const auto& clean = pages[0].at("tables").at(0).at("cells");
    const auto& shaded = pages[1].at("tables").at(0).at("cells");
    ASSERT_EQ(clean.size(), 6u);
    ASSERT_EQ(shaded.size(), clean.size());
    for (size_t i = 0; i < clean.size(); ++i) {
        SCOPED_TRACE(clean[i].at("id").dump());
        EXPECT_EQ(shaded[i].at("id"), clean[i].at("id"));
        EXPECT_EQ(shaded[i].at("bounds"), clean[i].at("bounds"));
        EXPECT_EQ(clean[i].at("artifact"), nullptr);
        const bool crossed = clean[i].at("row") == 2 || clean[i].at("column") == 1;
        const auto& attempts = shaded[i].at("attempts");
        EXPECT_EQ(!shaded[i].at("artifact").is_null(), crossed);
        if (crossed) {
            ASSERT_EQ(attempts.size(), 3u);
            EXPECT_EQ(attempts[1].at("retryReason"), "artifact");
            EXPECT_EQ(attempts[2].at("preparation"), "corrected");
        } else {
            EXPECT_EQ(attempts.size(), clean[i].at("attempts").size());
        }
    }
}

TEST_F(CliProtocol, DetailedDebugRejectsUnsafeStemsAndSymlinkConflicts) {
    const auto name = pdf.filename().string();
    for (const auto* invalid : {"..pdf", "...pdf"}) {
        fs::copy_file(pdf, invalid);
        ASSERT_NO_FATAL_FAILURE(run_cli("pdf_extract_tables_debug", {invalid}));
        EXPECT_EQ(exit_code, 1);
    }
    ASSERT_NO_FATAL_FAILURE(run_cli("pdf_extract_tables_debug", {pdf.string()}));
    EXPECT_EQ(exit_code, 1);
    EXPECT_FALSE(fs::exists("output"));
    fs::create_directory("elsewhere");
    for (const fs::path& link :
         std::vector<fs::path>{"output", "output/debug", fs::path("output/debug") / pdf.stem()}) {
        SCOPED_TRACE(link.string());
        fs::create_directory_symlink(root / "elsewhere", link);
        ASSERT_NO_FATAL_FAILURE(run_cli("pdf_extract_tables_debug", {name}));
        EXPECT_EQ(exit_code, 1);
        EXPECT_TRUE(fs::is_empty("elsewhere"));
        ASSERT_TRUE(fs::remove(link));
        fs::create_symlink(root / "missing", link);
        ASSERT_NO_FATAL_FAILURE(run_cli("pdf_extract_tables_debug", {name}));
        EXPECT_EQ(exit_code, 1);
        EXPECT_TRUE(fs::is_symlink(link));
        ASSERT_TRUE(fs::remove(link));
        fs::create_directory(link);
    }
    ASSERT_NO_FATAL_FAILURE(run_cli("pdf_extract_tables_debug", {name}));
    EXPECT_EQ(exit_code, 1);
}

TEST_F(CliProtocol, DetailedDebugDoesNotPublishTruncatedPdfsOnWriteFailure) {
    // Force a short buffered write in the child, not a fatal SIGXFSZ.
    ASSERT_NO_FATAL_FAILURE(
        run_cli("pdf_extract_tables_debug", {pdf.filename().string()}, false, 1024));
    EXPECT_EQ(exit_code, 1);
    EXPECT_TRUE(stdout_text.empty());
    EXPECT_FALSE(stderr_text.empty());
    EXPECT_TRUE(fs::is_empty(fs::path("output/debug") / pdf.stem()));
}

TEST_F(CliProtocol, PublishesCorrectedPreviewBeforeLaterStagesAndResult) {
    // Derive a write limit from this build's actual blank-page PDFs. Let the
    // original-frame previews finish but fail while publishing a later overlay.
    ASSERT_NO_FATAL_FAILURE(run_cli("pdf_extract_tables_debug", {pdf.filename().string()}));
    ASSERT_EQ(exit_code, 0) << stderr_text;
    const auto reference = fs::path("output/debug") / pdf.stem();
    const auto previews = {"01_grayscale.pdf", "01a_detected_artifacts.pdf",
                           "01b_artifact_mask.pdf", "01c_corrected_grayscale.pdf"};
    rlim_t limit = 0;
    for (const auto* name : previews)
        limit = std::max<rlim_t>(limit, fs::file_size(reference / name));
    ASSERT_GT(fs::file_size(reference / "11_table_cells.pdf"), limit);
    fs::copy_file(pdf, "limited.pdf");
    ASSERT_NO_FATAL_FAILURE(run_cli("pdf_extract_tables_debug", {"limited.pdf"}, false, limit));
    ASSERT_EQ(exit_code, 1);
    const fs::path run = "output/debug/limited";
    for (const auto* name : previews)
        EXPECT_EQ(parsing::pdf::open_document(run / name)->pages(), 1);
    EXPECT_FALSE(fs::exists(run / "11_table_cells.pdf"));
    EXPECT_FALSE(fs::exists(run / "report.json"));
    EXPECT_FALSE(fs::exists(run / "20_result.json"));
}

TEST_F(CliProtocol, DetailedDebugRemovesUnfinishedPdfsOnLateFailure) {
    test_support::create_late_render_failure("broken.pdf");
    ASSERT_NO_FATAL_FAILURE(run_cli("pdf_extract_tables_debug", {"broken.pdf"}));
    EXPECT_EQ(exit_code, 1);
    EXPECT_TRUE(stdout_text.empty());
    EXPECT_TRUE(fs::is_empty("output/debug/broken"));
}

TEST_F(CliProtocol, FastAndDebugPreserveTableData) {
    const auto table_pdf = root / "table.pdf";
    ASSERT_NO_THROW(test_support::create_pdf_fixture(table_pdf, true));
    Json fast;
    ASSERT_NO_FATAL_FAILURE(invoke("pdf_extract_tables", request(table_pdf), "", fast));
    const auto expected = Json::parse(R"([{"page": 1, "table": [["FIRST"]]}])");
    EXPECT_EQ(fast["data"], expected);
    Json debug;
    const auto req = request(table_pdf);
    ASSERT_NO_FATAL_FAILURE(invoke("pdf_extract_tables_debug", req, "", debug));
    const fs::path workspace = req.at("workspace").get<std::string>();
    const auto run = workspace / "output/debug/document";
    EXPECT_FALSE(fs::exists(workspace / "output/contrast_docs"));
    EXPECT_EQ(debug["artifacts"]["report"], (run / "report.json").string());
    EXPECT_EQ(debug["artifacts"]["pdf"], (run / "19_final_result.pdf").string());
    EXPECT_EQ(debug["artifacts"]["json"], (run / "20_result.json").string());
    EXPECT_EQ(debug["hasTables"], true);
    EXPECT_EQ(debug["artifacts"].size(), 3U);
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
