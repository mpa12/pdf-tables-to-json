#include "io/subprocess.h"
#include "pipeline/pdf_extract_tables_debug.h"

namespace parsing::process_pdf_debug {

void run_stage(const fs::path& executable, const fs::path& input) {
    const std::string command = executable.string();
    const std::string argument = input.string();
    std::cout << "Running: " << executable.filename().string() << " " << argument << std::endl;
    const int status = io::run_process(command, {argument}, false, "Cannot start process.",
                                       "Cannot wait for process.");
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        throw std::runtime_error(
            executable.filename().string() +
            (WIFEXITED(status) ? " failed with exit code " + std::to_string(WEXITSTATUS(status))
                               : " terminated by signal " + std::to_string(WTERMSIG(status))));
    }
}

void process_pdf_debug(const fs::path& input, const fs::path& binaries) {
    if (input.is_absolute() || !fs::is_regular_file(input)) {
        throw std::runtime_error("Pass a relative path to an existing PDF file.");
    }
    const fs::path contrast = fs::path("output/contrast_docs") / input.filename();
    const fs::path denoised = fs::path("output/denoise_docs") / input.filename();
    const fs::path rotated = fs::path("output/rotated_docs") / input.filename();
    const fs::path tables = fs::path("output/detect_tables_docs") / input.filename();
    const fs::path text = fs::path("output/text_layer_docs") / input.filename();
    fs::path json_name = input.filename();
    json_name.replace_extension(".json");
    const fs::path json = fs::path("output/json_docs") / json_name;
    // Check all outputs before starting, so an old result cannot be reused by mistake.
    for (const auto& output : {contrast, denoised, rotated, tables, text, json}) {
        if (fs::exists(fs::symlink_status(output))) {
            throw std::runtime_error("Output already exists; move or remove it first: " +
                                     output.string());
        }
    }
    for (const auto* program : {"pdf_enhance_contrast", "pdf_denoise", "pdf_deskew",
                                "pdf_filter_table_pages", "pdf_add_text_layer",
                                "pdf_extract_tables_from_text_layer"}) {
        if (access((binaries / program).c_str(), X_OK) != 0) {
            throw std::runtime_error("Executable is unavailable: " + (binaries / program).string());
        }
    }
    run_stage(binaries / "pdf_enhance_contrast", input);
    if (!fs::is_regular_file(contrast)) throw std::runtime_error("Contrast output is missing.");
    run_stage(binaries / "pdf_denoise", contrast);
    if (!fs::is_regular_file(denoised)) throw std::runtime_error("Denoise output is missing.");
    run_stage(binaries / "pdf_deskew", denoised);
    if (!fs::is_regular_file(rotated)) throw std::runtime_error("Rotation output is missing.");
    run_stage(binaries / "pdf_filter_table_pages", rotated);
    if (!fs::exists(tables)) {
        std::cout << "No tables found; OCR and JSON stages skipped.\n";
        return;
    }
    if (!fs::is_regular_file(tables))
        throw std::runtime_error("Table detection output is invalid.");
    run_stage(binaries / "pdf_add_text_layer", tables);
    if (!fs::is_regular_file(text)) throw std::runtime_error("OCR output is missing.");
    run_stage(binaries / "pdf_extract_tables_from_text_layer", text);
    if (!fs::is_regular_file(json)) throw std::runtime_error("JSON output is missing.");
    std::cout << "Saved outputs:\n"
              << contrast.string() << '\n'
              << denoised.string() << '\n'
              << rotated.string() << '\n'
              << tables.string() << '\n'
              << text.string() << '\n'
              << json.string() << '\n';
}

} // namespace parsing::process_pdf_debug
