# Build, CLI usage, and C++ integration

[Start here](0_start_here.md) · [Architecture](2_architecture.md) · [Protocol](3_cli_json_protocol.md)

## Build and runtime requirements

The project uses C++17 and CMake 3.16 or newer. CMake discovers OpenCV, Poppler C++, Cairo, Tesseract, and Leptonica through pkg-config, plus nlohmann JSON and threads. The current deployment targets Linux/POSIX: subprocesses use POSIX APIs, and protocol/debug executable discovery uses `/proc/self/exe`.

The Debian package set used by the project is:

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

Installation currently installs executables, not a packaged C++ SDK with exported CMake targets or installed headers. OCR needs models for the requested languages. The Dockerfile pins Russian and English `tessdata_best` models; other model versions may change recognition results. `qpdf` must be available on PATH for the standalone text-layer/debug path. The in-memory pipeline does not launch it.

## Native Debian package

The project builds a `pdf-tables-to-json` `.deb` package for **Ubuntu 24.04 amd64**. After downloading a package for that system:

```sh
sudo apt install ./pdf-tables-to-json_0.1.0_amd64.deb
process_pdf documents/1.pdf
```

`apt` resolves system libraries, fonts, and Russian/English OCR models. Distribution models may differ from the pinned Docker models. Install the PHP wrapper separately and configure its binary directory as `/usr/bin`.

See [building and distributing packages](11_packaging.md) for CPack commands, CI artifacts, and GitHub Releases.

## Docker

```sh
LOCAL_UID=$(id -u) LOCAL_GID=$(id -g) docker compose up -d --build
docker compose exec -T pdf-tools process_pdf input.pdf > tables.json
docker compose down
```

Supply `input.pdf` in the project directory before running. Compose mounts the project as `/project`, uses the `pdf-tools` image/container/service name, and defaults to UID/GID 1000:1000 when overrides are absent. The container stays idle until a command is run; it exposes no service port. The host shell creates `tables.json` in this example.

The Docker build compiles, runs CTest, and installs all nine executables. It requires package/model download access. The final image contains runtime dependencies and models, not the compiler or tests. Rebuild after source changes; the source mount does not rebuild installed executables.

## End-to-end extraction

```sh
./build/bin/process_pdf input.pdf > tables.json
./build/bin/process_pdf input.pdf 4 > tables.json
```

The optional worker count is 1–32, default 2. Stages and OCR languages (`rus+eng`) otherwise use fixed defaults. The program writes a table array to stdout, or `[]` if no tables are extracted. It creates no intermediate files. Results are ordered by source page; `page` counts pages retained by detection, **not original PDF page numbers**. See the [schema](9_table_export.md).

The CLI suppresses library diagnostics during processing and reports fatal exceptions on stderr. Page-processing failures produce no final array; stdout write failures can still leave partial output. Shell redirection creates/truncates its destination before the program runs, so check the exit status rather than file existence. Native calls do not apply the CLI's diagnostic suppression.

## Debug pipeline

```sh
./build/bin/process_pdf_debug input.pdf
```

This invokes adjacent executables, without a shell or PATH lookup, in this order:

1. `contrast_pdf` → `output/contrast_docs/input.pdf`
2. `denoise_pdf` → `output/denoise_docs/input.pdf`
3. `rotate_pdf` → `output/rotated_docs/input.pdf`
4. `detect_tables_pdf` → `output/detect_tables_docs/input.pdf`
5. `text_layer_pdf` → `output/text_layer_docs/input.pdf`
6. `tables_to_json` → `output/json_docs/input.json`

All six destination paths and helper availability are checked before processing. Existing output causes failure; completed stages remain after later failures. No-table detection stops successfully after step 4, without creating the detected PDF or running OCR/export. Red-line visualization is not a pipeline stage.

Use a new workspace for each job. Fast and debug modes share core algorithms but differ in intermediate rasterization, PDF text-layer assembly, and word extraction; identical OCR strings are not guaranteed.

## Positional command reference

All input paths below are relative to the process working directory. File output directories are created as needed. PDF outputs retain the input filename; JSON outputs replace its extension with `.json`.

| Command | Optional arguments | Default output directory |
|---|---|---|
| `contrast_pdf input.pdf` | `threshold` (0–255; 180) | `output/contrast_docs` |
| `denoise_pdf input.pdf` | `max_area` (1–1000; 4), `threshold` (1–255; 245) | `output/denoise_docs` |
| `rotate_pdf input.pdf` | none | `output/rotated_docs` |
| `red_lines_pdf input.pdf` | none | `output/red_lines` |
| `detect_tables_pdf input.pdf` | none | `output/detect_tables_docs` |
| `text_layer_pdf input.pdf` | languages (`rus+eng`) | `output/text_layer_docs` |
| `tables_to_json input.pdf` | none | `output/json_docs` |
| `process_pdf input.pdf` | workers (1–32; 2) | stdout only |
| `process_pdf_debug input.pdf` | none | stage directories above |

Legacy tools generally log progress to stdout and errors/warnings to stderr; only `process_pdf` promises an array on stdout. Wrong positional argument counts return 2; caught processing/validation exceptions return 1; success returns 0. For structured errors, configurable output destinations, and absolute paths use [protocol mode](3_cli_json_protocol.md), not log parsing.

## Calling C++ directly

Headers live under `src/`. Functions are grouped into `parsing::<tool_name>` namespaces; the shared detector uses `line_detection`. Each executable links its `<tool_name>_core` target. Use these build-tree targets when embedding the checkout:

```cmake
add_subdirectory(path/to/parsing parsing-build)
add_executable(table_app main.cpp)
target_link_libraries(table_app PRIVATE process_pdf_core)
```

The containing CMake project should enable C++17. The subdirectory builds the project's tool targets as well. Tests can be disabled at configuration time with `-DBUILD_TESTING=OFF` when they are not wanted.

```cpp
#include "pipeline/process_pdf.h"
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

This high-level function returns `ProcessingResult`, with one `PageResult` per source page (`kept`, `tables`, and extraction `stats`), and does not publish output. `write_result` serializes the retained-page result to a caller-owned stream using the same table serializer as standalone export. Callers own flushing and checking the output stream. This replaces the previous `void`/stdout API; embedding callers must explicitly serialize if they want JSON. File-oriented functions retain their relative-path/output-directory rules. For application-owned images and structured results, use `text_layer_pdf::recognize_image` and `tables_to_json::extract_tables`; see [architecture and contracts](2_architecture.md). These headers expose implementation helpers as well as entry points; there is no separate stable binary ABI promised here.

## Code style checks

PHP uses Laravel Pint's Laravel preset; C++ uses clang-format **14**, configured in `.clang-format`. These check formatting, not semantic bugs or type safety. Install clang-format 14 using your system package manager and PHP development dependencies with `composer --working-dir=bindings/php install`.

Run checks from the repository root:

```sh
composer --working-dir=bindings/php lint
cmake -P cmake/Format.cmake
```

Apply formatting explicitly:

```sh
composer --working-dir=bindings/php format
cmake -DFIX=ON -P cmake/Format.cmake
```

Pint checks PHP sources, configuration, and tests, excluding `vendor` by default. The C++ script checks `.cpp` and `.h` files in `apps`, `src`, and `tests`, never build directories. It needs no configured build or PDF dependencies. If the executable is not on PATH, pass `-DCLANG_FORMAT=/path/to/clang-format-14` before `-P`.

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

For PHP's independent test-double suite and optional Laravel smoke test, see the [binding documentation](../bindings/php/README.md).
