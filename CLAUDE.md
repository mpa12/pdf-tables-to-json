# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Build, test, and formatting

Run commands from the repository root unless stated otherwise. **Local execution uses Docker Compose, not host-native binaries.** Use the Docker commands below to build, test, and run the native tools; do not assume CMake or native dependencies are installed on the host. The project uses C++17 and CMake.

### Local execution (Docker)

```bash
LOCAL_UID=$(id -u) LOCAL_GID=$(id -g) docker compose up -d --build
docker compose exec -T pdf-tools process_pdf documents/1.pdf 2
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

# Build and run one test executable's cases (CTest names start with the tool prefix).
cmake --build build --target test_table_extraction --parallel 2
ctest --test-dir build -R '^table_extraction\.' --output-on-failure

# Run a test category; other primary labels: integration, e2e, regression.
ctest --test-dir build -L unit --output-on-failure

# Run the in-memory pipeline, optionally specifying 1–32 workers (default 2).
./build/bin/process_pdf documents/1.pdf 2
```

Tests use GoogleTest and GoogleMock, linked only when `BUILD_TESTING` is enabled. `tests/CMakeLists.txt` registers individual cases through `gtest_discover_tests`; CTest names have the form `<tool>.<suite>.<case>`. Use GoogleTest assertions and GoogleMock matchers rather than custom assertion helpers; production dependencies need not be mocked. Unit tests exercise in-memory algorithms; integration tests cover PDF/IO/OCR; e2e tests cover pipelines and the JSON protocol. Tests link core libraries rather than including implementation `.cpp` files. Synthetic fixtures need no files from `documents/`. Debug/protocol tests depend on adjacent built CLI binaries.

The two real-PDF regression tests use `GTEST_SKIP()` unless configured with `-DTABLES_REGRESSION_PDF=/absolute/path/original.pdf` and/or `-DTABLES_REGRESSION_V2_PDF=/absolute/path/v2.pdf`. These require specific text-layer documents, not arbitrary PDFs; see `tests/regression/README.md`. `documents/` and `output/` are ignored local data.

```bash
# PHP 8.3+ package dependencies, contract tests, and formatting checks.
composer --working-dir=bindings/php install
composer --working-dir=bindings/php test
composer --working-dir=bindings/php lint

# C++ formatting check: requires clang-format 14, no configured build needed.
cmake -P cmake/Format.cmake

# Apply formatting explicitly.
composer --working-dir=bindings/php format
cmake -DFIX=ON -P cmake/Format.cmake
```

PHP tests use PHPUnit 12.5 and fake native executables; they do not prove native OCR behavior. Filter cases with `composer --working-dir=bindings/php test -- --filter testName`. Suites and bootstrap are configured in `bindings/php/phpunit.xml.dist`. `composer --working-dir=bindings/php test:laravel` additionally requires Laravel dependencies; CI installs `laravel/framework:^12.0` before running it. PHP formatting uses Pint's Laravel preset. C++ formatting is defined by `.clang-format`; configured builds also expose `lint-cpp` and `format-cpp` targets.

### CI and packaging

CI uses the Docker build stage for native tests and separately checks C++ formatting and PHP tests/formatting/Laravel integration. Debian packaging uses `(cd build && cpack -G DEB)` after a native build, requires `dpkg-dev`, and writes to `build/packages/`; see `docs/11_packaging.md` for the Ubuntu 24.04 amd64 target.

## Architecture

This is a native PDF table extraction library with nine thin CLI adapters and a subprocess-based PHP binding. `CMakeLists.txt` creates a `<tool>_core` library and an executable for each tool; shared libraries provide line detection, raster writing, IO, and the CLI protocol. Keep algorithms in `src/`, not `apps/`, which handles arguments, protocol dispatch, and exit/error behavior.

- **Fast path — `src/pipeline/process_pdf.cpp`:** render each page once at 300 DPI → threshold → convert grayscale back to BGR → denoise → deskew → select table pages → OCR → reconstruct cells/export JSON. It calls core functions directly, keeps intermediate images in memory, and does not create a searchable PDF or launch stage executables.
- **Debug path — `src/pipeline/process_pdf_debug.cpp`:** invokes six sibling executables for contrast, denoise, rotation, table detection, text layering, and export. It preserves intermediate PDFs, preflights output conflicts, and stops before OCR/export when no pages are selected. Re-rendering and PDF text-layer extraction mean its results need not exactly match the fast path. Previously published stages remain after later failures.
- **Processing layers:** `src/image/` owns pixel transforms and shared line geometry; `src/pdf/` handles PDF wrappers and Cairo raster output; `src/ocr/` recognizes text and builds text layers; `src/tables/` selects pages and reconstructs ruled cells; `src/io/` owns publication, shell-free subprocesses, and the machine protocol.

### Contracts to preserve

- Fast processing serializes access to the shared Poppler document and clones rendered buffers before their owner dies. OCR engines are lazy, worker-local, and reused, never shared concurrently. All futures are joined before propagating failure or writing JSON; output remains source ordered.
- JSON `page` is the **1-based retained-page index**, not the original PDF page number. Page selection does not guarantee exportable cells. The fast CLI emits `[]` for no tables and emits no JSON on failure.
- Images are normally `CV_8UC3` BGR, but contrast returns grayscale. Geometry masks use top-left pixel coordinates; OCR/export word boxes use top-left PDF points (`pixels * 72 / dpi`). Words and images must refer to the same transformed frame and DPI. Tesseract bounding boxes already include the recognition rectangle offset.
- Shared `line_detection::detect/rasterize` exposes centerlines and stroke thickness; rasterization is geometry-only, not ink recovery. Consumer-specific line erasure/repair belongs outside this shared contract.
- Export reconstructs enclosed rectangular ruled cells, assigns each word to its greatest-overlap cell, and omits outside text. Tables may be ragged: there is no rectangular padding or rowspan/colspan metadata. Standalone `tables_to_json` reads existing PDF text; it does not perform OCR.
- Legacy positional CLIs require relative input paths; outputs are relative to the process working directory. File publication is no-overwrite, using hard links, including protection against existing symlink entries. Debug helpers are resolved beside the executable, not through PATH. The fast path does not use or check `output/`.

## JSON protocol and PHP binding

Every executable supports the version-1 JSON adapter in `src/io/cli_protocol.cpp`. It validates operation-specific options, claims a single-use workspace with `.cli-protocol`, stages the absolute input as `input/document.pdf`, and runs the same executable in positional mode with that workspace as cwd. stdout must remain a single response envelope: legacy chatter goes to stderr and fast JSON is captured as `result.json`.

`hasTables` is operation-dependent: detector/debug use retained-page artifact existence, whereas fast/export use nonempty exported data. No-table detection can succeed without an output artifact.

`bindings/php/` is a Symfony Process client, not FFI and not a Docker launcher. PHP and native binaries must share a filesystem. Composer does not install native binaries, system libraries, or OCR models. Each call owns a private workspace with strict response/artifact containment checks. Successful calls return an `OperationResult`; callers explicitly invoke `cleanup()` to remove workspace artifacts. Caller-supplied output survives cleanup; failures clean the workspace. Laravel only configures/binds this same client.

Adding options or operations requires coordinated changes to positional parsing/core validation, protocol option allowlists and argument mapping, artifact/response mapping, and PHP public methods/validation. Do not change only the CLI adapter.

For details, start with `docs/0_start_here.md` and `docs/2_architecture.md`; protocol contracts are in `docs/3_cli_json_protocol.md`, OCR in `docs/8_ocr_and_text_layers.md`, cell reconstruction in `docs/9_table_export.md`, and PHP setup/API in `bindings/php/README.md`.
