# Build, CLI usage, and C++ integration

[Start here](0_start_here.md) · [Architecture](2_architecture.md) · [Protocol](3_cli_json_protocol.md)

## Build and runtime requirements

You need C++17 and CMake 3.16 or later. CMake uses pkg-config to find OpenCV, Poppler C++, Cairo, Tesseract and Leptonica. It also looks for nlohmann JSON and threads.

The tools target Linux. They use POSIX APIs to start child processes and `/proc/self/exe` to find executables in protocol and debug modes.

On Debian, the project uses these packages:

```text
g++ cmake make pkg-config libgtest-dev libgmock-dev libopencv-dev libpoppler-cpp-dev libcairo2-dev
nlohmann-json3-dev libtesseract-dev libleptonica-dev tesseract-ocr-rus
tesseract-ocr-eng fonts-dejavu-core qpdf
```

From the project root:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 2
ctest --test-dir build --output-on-failure
```

Tests use GoogleTest and GoogleMock, with individual cases discovered by CTest. These dependencies are only required with `BUILD_TESTING=ON` (the default) and are not installed into the runtime image. See [test commands and conventions](../tests/README.md).

Executables are written to `build/bin/`. Optional installation:

```sh
cmake --install build --prefix "$HOME/.local"
```

The installer provides executables, not a C++ SDK. It does not install headers or export CMake targets.

- **OCR:** Install models for the languages you request. The Dockerfile pins Russian and English `tessdata_best` models. Other versions may produce different text.
- **Text layers and debugging:** Put `qpdf` on `PATH` for `pdf_add_text_layer` and `pdf_extract_tables_debug`. The in-memory `pdf_extract_tables` pipeline does not run `qpdf`.

## Native Debian package

The project builds separate amd64 packages for **Debian 12** and **Ubuntu 24.04**. Use the [release installer](../README.md#install-the-cli) or install a locally built package:

```sh
sudo apt install ./build/packages/pdf-tables-to-json_0.4.0_amd64.deb
pdf_extract_tables documents/1.pdf
```

`apt` resolves system libraries, fonts, and Russian/English OCR models. Distribution models may differ from the pinned Docker models.

See [building and distributing packages](11_packaging.md) for CPack commands, CI artifacts, and GitHub Releases.

## Docker

```sh
LOCAL_UID=$(id -u) LOCAL_GID=$(id -g) docker compose up -d --build
docker compose exec -T pdf-tools pdf_extract_tables input.pdf > tables.json
docker compose down
```

Put `input.pdf` in the project directory. The host shell writes `tables.json`.

Compose mounts the project at `/project` and names the image, container and service `pdf-tools`. The default UID and GID are `1000:1000`. The container waits for commands and exposes no port.

The Docker build compiles, runs CTest, and installs all nine executables. It requires package/model download access. The final image contains runtime dependencies and models, not the compiler or tests. Rebuild after source changes; the source mount does not rebuild installed executables.

## End-to-end extraction

Choose one command and a new output filename. The shell clears an existing `tables.json` before the command starts.

```sh
./build/bin/pdf_extract_tables input.pdf > tables.json
./build/bin/pdf_extract_tables input.pdf 4 > tables.json
```

Choose 1–32 workers (default: 2). The processing stages and OCR languages (`rus+eng`) are fixed.

The command writes a JSON array to stdout and creates no intermediate files. If it extracts no tables, it prints `[]`. Results follow the source order, but `page` counts **only the pages the detector kept**. See the [schema](9_pdf_extract_tables_from_text_layer.md).

Check the exit status, not just the output file. If a page fails, the CLI prints no array. If writing to stdout fails, the file may contain only part of the array.

The CLI hides library diagnostics and reports fatal errors on stderr. Direct C++ calls do not hide diagnostics.

## Debug pipeline

```sh
./build/bin/pdf_extract_tables_debug input.pdf
```

This invokes adjacent executables, without a shell or PATH lookup, in this order:

1. `pdf_enhance_contrast` → `output/contrast_docs/input.pdf`
2. `pdf_denoise` → `output/denoise_docs/input.pdf`
3. `pdf_deskew` → `output/rotated_docs/input.pdf`
4. `pdf_filter_table_pages` → `output/detect_tables_docs/input.pdf`
5. `pdf_add_text_layer` → `output/text_layer_docs/input.pdf`
6. `pdf_extract_tables_from_text_layer` → `output/json_docs/input.json`

Before starting, the command checks all six output paths and helper programs. It stops if an output already exists. If a later step fails, earlier files remain.

If step 4 finds no tables, the command succeeds without saving a filtered PDF or running OCR and export. The pipeline does not draw red lines.

Use a new workspace for each job. Debug mode renders pages again, adds a text layer and reads words back from the PDF. These steps can change the OCR results compared with fast mode.

## Positional command reference

All input paths below are relative to the process working directory. File output directories are created as needed. PDF outputs retain the input filename; JSON outputs replace its extension with `.json`.

| Command | Optional arguments | Default output directory |
|---|---|---|
| `pdf_enhance_contrast input.pdf` | `threshold` (0–255; 180) | `output/contrast_docs` |
| `pdf_denoise input.pdf` | `max_area` (1–1000; 4), `threshold` (1–255; 245) | `output/denoise_docs` |
| `pdf_deskew input.pdf` | none | `output/rotated_docs` |
| `pdf_highlight_lines input.pdf` | none | `output/red_lines` |
| `pdf_filter_table_pages input.pdf` | none | `output/detect_tables_docs` |
| `pdf_add_text_layer input.pdf` | languages (`rus+eng`) | `output/text_layer_docs` |
| `pdf_extract_tables_from_text_layer input.pdf` | none | `output/json_docs` |
| `pdf_extract_tables input.pdf` | workers (1–32; 2) | stdout only |
| `pdf_extract_tables_debug input.pdf` | none | stage directories above |

Legacy tools generally log progress to stdout and errors/warnings to stderr; only `pdf_extract_tables` promises an array on stdout. Wrong positional argument counts return 2; caught processing/validation exceptions return 1; success returns 0. For structured errors, configurable output destinations, and absolute paths use [protocol mode](3_cli_json_protocol.md), not log parsing.

## Calling C++ directly

Headers live under `src/`. The CLI names differ from the C++ module names. For example, `pdf_extract_tables` links `process_pdf_core` and calls `parsing::process_pdf::process_pdf`. See the `add_tool` calls in [CMakeLists.txt](../CMakeLists.txt) for the full mapping. Use these build-tree targets when embedding the checkout:

```cmake
add_subdirectory(path/to/parsing parsing-build)
add_executable(table_app main.cpp)
target_link_libraries(table_app PRIVATE process_pdf_core)
```

The containing CMake project should enable C++17. The subdirectory builds the project's tool targets as well. Tests can be disabled at configuration time with `-DBUILD_TESTING=OFF` when they are not wanted.

```cpp
#include "pipeline/pdf_extract_tables.h"
#include <exception>
#include <iostream>

int main() {
    try {
        const auto result = parsing::process_pdf::process_pdf("input.pdf", 2);
        parsing::process_pdf::write_result(std::cout, result);
        std::cout.flush();
        if (!std::cout) throw std::runtime_error("Cannot write JSON.");
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
```

`process_pdf` returns a `ProcessingResult` with one `PageResult` per source page. Each entry contains `kept`, `tables`, and extraction `stats`. Unlike the old `void` API, this function does not print JSON.

To export the retained pages, call `write_result`, then flush the stream and check for errors. `write_result` uses the same JSON serializer as `pdf_extract_tables_from_text_layer`.

File-based functions follow the CLI rules for relative paths and output directories. If your application already has page images in memory, use `text_layer_pdf::recognize_image` and `tables_to_json::extract_tables`. See [architecture and contracts](2_architecture.md).

The headers expose internal helpers as well as entry points. The project does not guarantee a stable binary ABI.

## Code style checks

C++ uses clang-format **14**, configured in `.clang-format`. This checks formatting, not semantic bugs or type safety. Install clang-format 14 using your system package manager.

Run checks from the repository root:

```sh
cmake -P cmake/Format.cmake
```

Apply formatting explicitly:

```sh
cmake -DFIX=ON -P cmake/Format.cmake
```

The C++ script checks `.cpp` and `.h` files in `apps`, `src`, and `tests`, never build directories. It needs no configured build or PDF dependencies. If the executable is not on PATH, pass `-DCLANG_FORMAT=/path/to/clang-format-14` before `-P`.

Configured builds also expose `lint-cpp` and `format-cpp` targets, for example `cmake --build build --target lint-cpp`.

## Tests

Tests link core libraries and generate synthetic images/PDFs in temporary directories. The default suite does not require repository documents. Integration tests exercise actual built binaries; debug tests depend on their adjacent helpers.

```sh
ctest --test-dir build -L fast --output-on-failure
ctest --test-dir build -L pdf --output-on-failure
ctest --test-dir build -L tables --output-on-failure
ctest --test-dir build -L integration --output-on-failure
ctest --test-dir build -L e2e --output-on-failure
```

`unit`/`fast` cover image algorithms; `integration` covers file I/O and PDF processing; `e2e` covers pipelines and the protocol. `pdf`, `tables`, and `ocr` are additional topical labels; labels overlap. See the [test suite guide](../tests/README.md) for the current layout. Optional real-document regressions are registered but skip with return code 77 when their configured inputs are absent. They expect dedicated regression inputs, not arbitrary PDFs; they are not required to follow these guides or use the library.
