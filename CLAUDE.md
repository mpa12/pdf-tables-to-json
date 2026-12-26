# CLAUDE.md

How to build, test and change this project with Claude Code (claude.ai/code).

## Build, test, and formatting

Run commands from the repository root unless noted otherwise. **Use Docker Compose, not host binaries.** Build, test and run the tools with the Docker commands below. The project uses C++17 and CMake, but the host may lack CMake and native dependencies.

### Local execution (Docker)

```bash
LOCAL_UID=$(id -u) LOCAL_GID=$(id -g) docker compose up -d --build
docker compose exec -T pdf-tools pdf_extract_tables documents/1.pdf 2
docker compose down

# Build and run the native test suite using the same build stage as CI.
docker build --target build --progress plain .
```

Compose mounts this checkout at `/project`; binaries are baked into the image, so native changes require rebuilding. The final runtime image contains installed tools, not the build toolchain or test executables. The Docker build stage runs CTest and installs the tools. It pins Russian/English `tessdata_best` models; distro models can produce different OCR text.

### Native build reference

These commands describe the underlying build for environments with the native toolchain installed; they are not the default local workflow. Binaries go to `build/bin/`.

Debian/Ubuntu dependencies: `g++ cmake make pkg-config libgtest-dev libgmock-dev libopencv-dev libpoppler-cpp-dev libcairo2-dev nlohmann-json3-dev libtesseract-dev libleptonica-dev tesseract-ocr-rus tesseract-ocr-eng fonts-dejavu-core qpdf`.

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 2
ctest --test-dir build --output-on-failure

# Build and run one test executable's cases (CTest names start with the test target name without `test_`).
cmake --build build --target test_table_extraction --parallel 2
ctest --test-dir build -R '^table_extraction\.' --output-on-failure

# Run a test category; other primary labels: integration, e2e, regression.
ctest --test-dir build -L unit --output-on-failure

# Run the in-memory pipeline, optionally specifying 1–32 workers (default 2).
./build/bin/pdf_extract_tables documents/1.pdf 2
```

Tests use GoogleTest and GoogleMock, linked only when `BUILD_TESTING` is enabled. `tests/CMakeLists.txt` registers individual cases through `gtest_discover_tests`; CTest names have the form `<test_name>.<suite>.<case>`. Use GoogleTest assertions and GoogleMock matchers rather than custom assertion helpers; production dependencies need not be mocked. Unit tests exercise in-memory algorithms; integration tests cover PDF/IO/OCR; e2e tests cover pipelines and the JSON protocol. Tests link core libraries rather than including implementation `.cpp` files. Synthetic fixtures need no files from `documents/`. Debug/protocol tests depend on adjacent built CLI binaries.

The two real-PDF regression tests use `GTEST_SKIP()` unless configured with `-DTABLES_REGRESSION_PDF=/absolute/path/original.pdf` and/or `-DTABLES_REGRESSION_V2_PDF=/absolute/path/v2.pdf`. These require specific text-layer documents, not arbitrary PDFs; see `tests/regression/README.md`. `documents/` and `output/` are ignored local data.

### Required C++ formatting check

After adding, editing, or renaming C++ sources, headers, or tests, **run the formatting check before building and after the last edit**. Use a Docker container with CMake and clang-format 14. Fix any formatting errors in the files you changed, then rerun the check. If you cannot run it or it still fails, report that explicitly. A successful build or test run does not replace this check.

```bash
# Check formatting from the repository root. No configured build is needed.
cmake -P cmake/Format.cmake

# Apply formatting explicitly.
cmake -DFIX=ON -P cmake/Format.cmake
```

C++ formatting is defined by `.clang-format`; configured builds also expose `lint-cpp` and `format-cpp` targets.

### CI and packaging

CI uses the Docker build stage for native tests and separately checks C++ formatting. Debian packaging uses `(cd build && cpack -G DEB)` after a native build, requires `dpkg-dev`, and writes to `build/packages/`; see `docs/11_packaging.md` for the Debian 12 and Ubuntu 24.04 amd64 targets.

## Architecture

The library extracts tables from PDFs. Nine CLI tools call the library. The PHP client is maintained in a [separate repository](https://github.com/mpa12/pdf-tables-to-json-php). `CMakeLists.txt` maps each CLI command to a separate module name (for example, `pdf_extract_tables` links `process_pdf_core`); shared libraries provide line detection, raster writing, IO, and the CLI protocol. Keep algorithms in `src/`, not `apps/`, which handles arguments, protocol dispatch, and exit/error behavior.

- **Fast path — `src/pipeline/pdf_extract_tables.cpp`:** render once at 300 DPI → owned grayscale → fixed and, if needed, adaptive threshold → denoise and align → select and repair the ruled grid → reuse PDF words where supported by ink → OCR remaining cells → export JSON. Column profiles can trigger retries, not substitutions. Borderless detection is test-only. It calls core functions directly, keeps intermediate images in memory, and does not create a searchable PDF or launch stage executables.
- **Detailed debug — `src/debug/trace_pdf.cpp`:** the default positional debug command observes the fast pipeline with one worker. It writes 19 PDFs and streams `report.json` by source page in `output/debug/<stem>/`. Capture physical cell identities during export, not from positions in ragged rows. Publish `20_result.json` last with the fast `write_result` serializer. Keep these diagnostics private.
- **Legacy debug — `src/pipeline/pdf_extract_tables_debug.cpp`:** `--legacy` invokes six sibling executables for contrast, denoise, rotation, table detection, text layering, and export. It preserves intermediate PDFs, preflights output conflicts, and stops before OCR/export when no pages are selected. Re-rendering and PDF text-layer extraction mean its results need not exactly match the fast path. Previously published stages remain after later failures.
- **Processing layers:** `src/image/` owns pixel transforms and shared line geometry; `src/pdf/` handles PDF wrappers and Cairo raster output; `src/ocr/` recognizes text and builds text layers; `src/tables/` selects pages and reconstructs ruled cells; `src/io/` owns publication, shell-free subprocesses, and the machine protocol.

### Contracts to preserve

- Fast processing serializes access to the shared Poppler document and converts the borrowed BGR render to owned grayscale before its owner dies. Read PDF words under the same mutex only after finding cells. OCR engines are lazy, worker-local, and reused, never shared concurrently. All futures are joined before propagating failure or writing JSON; output remains source ordered.
- JSON `page` is the **1-based retained-page index**, not the original PDF page number. Page selection does not guarantee exportable cells. The fast CLI emits `[]` for no tables and emits no JSON on failure.
- Standalone transforms normally use `CV_8UC3` BGR. Contrast returns grayscale. Fast processing uses `CV_8UC1` after rendering. Geometry masks use top-left pixel coordinates; OCR/export word boxes use top-left PDF points (`pixels * 72 / dpi`). Words and images must refer to the same transformed frame and DPI. Tesseract bounding boxes already include the recognition rectangle offset.
- Shared `line_detection::detect/rasterize` exposes centerlines and stroke thickness; rasterization is geometry-only, not ink recovery. Consumer-specific line erasure/repair belongs outside this shared contract.
- Export reconstructs enclosed rectangular ruled cells, assigns each word to its greatest-overlap cell, and omits outside text. Tables may be ragged: there is no rectangular padding or rowspan/colspan metadata. Standalone `pdf_extract_tables_from_text_layer` reads existing PDF text; it does not perform OCR.
- The fast CLI accepts absolute or relative input paths. Other positional CLIs require relative input paths; outputs are relative to the process working directory. File publication is no-overwrite, using hard links, including protection against existing symlink entries. Debug helpers are resolved beside the executable, not through PATH. The fast path does not use or check `output/`.

## JSON protocol

Every executable supports the version-1 JSON adapter in `src/io/cli_protocol.cpp`. It validates operation-specific options, claims a single-use workspace with `.cli-protocol`, stages the absolute input as `input/document.pdf`, and runs the same executable in positional mode with that workspace as cwd. For debug, version 1 explicitly selects `--legacy`, never the detailed trace. stdout must remain a single response envelope: legacy chatter goes to stderr and fast JSON is captured as `result.json`.

`hasTables` is operation-dependent: detector/debug use retained-page artifact existence, whereas fast/export use nonempty exported data. No-table detection can succeed without an output artifact.

When adding options or operations, update more than the CLI adapter. Update positional parsing, core validation, allowed protocol options, argument mapping, output files and response fields together. Update affected clients in their own repositories.

For details, start with `docs/0_start_here.md` and `docs/2_architecture.md`; protocol contracts are in `docs/3_cli_json_protocol.md`, OCR in `docs/8_pdf_add_text_layer.md`, cell reconstruction in `docs/9_pdf_extract_tables_from_text_layer.md`.
