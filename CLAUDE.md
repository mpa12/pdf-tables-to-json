# CLAUDE.md

How to build, test and change this project with Claude Code (claude.ai/code).

## Build, test, and formatting

Run commands from the repository root unless noted otherwise. **Use Docker Compose, not host binaries.** Build, test and run the tools with the Docker commands below. The project uses C++17 and CMake, but the host may lack CMake and native dependencies.

### Local execution (Docker)

After C++ edits, run the required formatting check below first.

```bash
LOCAL_UID=$(id -u) LOCAL_GID=$(id -g) docker compose up -d --build
docker compose exec -T pdf-tools pdf_extract_tables documents/1.pdf 2
docker compose down

# Build and run the native test suite using the same build stage as CI.
docker build --target build --progress plain .
```

Compose mounts this checkout at `/project`; binaries are baked into the image, so native changes require rebuilding. The final runtime image contains installed tools, not the build toolchain or test executables. The Docker build stage runs CTest and installs the tools. It pins Russian/English `tessdata_best` models; distro models can produce different OCR text.

### Test conventions

See `docs/development/contributing.md` for Docker commands to run individual cases and `tests/README.md` for labels. Tests use GoogleTest and GoogleMock, linked only when `BUILD_TESTING` is enabled. `tests/CMakeLists.txt` registers individual cases through `gtest_discover_tests`; CTest names have the form `<test_name>.<suite>.<case>`. Use GoogleTest assertions and GoogleMock matchers rather than custom assertion helpers; production dependencies need not be mocked. Unit tests exercise in-memory algorithms; integration tests cover PDF/IO/OCR; e2e tests cover pipelines and the JSON protocol. Tests link core libraries rather than including implementation `.cpp` files. Synthetic fixtures need no files from `documents/`. Protocol tests depend on the built CLI binaries.

`documents/` and `output/` are ignored local data.

### Required C++ formatting check

After adding, editing, or renaming C++ sources, headers, or tests, **run the formatting check before building and after the last edit**. Use a Docker container with CMake and clang-format 14. Fix any formatting errors in the files you changed, then rerun the check. If you cannot run it or it still fails, report that explicitly. A successful build or test run does not replace this check.

```bash
docker build --target analysis --progress plain -t pdf-tools:analysis .
docker run --rm --network none -v "$PWD:/src:ro" pdf-tools:analysis cmake -P cmake/Format.cmake
```

See `docs/development/contributing.md#formatting` for fixing individual files. Avoid reformatting unrelated changes.

### CI and packaging

CI uses the Docker build stage for native tests and separately checks C++ formatting. Debian packaging uses `(cd build && cpack -G DEB)` after a native build, requires `dpkg-dev`, and writes to `build/packages/`; see `docs/development/packaging.md` for the Debian 12 and Ubuntu 24.04 amd64 targets.

## Architecture

The library extracts tables from PDFs. Nine CLI tools call the library. The PHP client is maintained in a [separate repository](https://github.com/mpa12/pdf-tables-to-json-php). `CMakeLists.txt` maps each CLI command to a separate module name (for example, `pdf_extract_tables` links `process_pdf_core`); shared libraries provide line detection, raster writing, IO, and the CLI protocol. Keep algorithms in `src/`, not `apps/`, which handles arguments, protocol dispatch, and exit/error behavior.

- **Fast path — `src/pipeline/pdf_extract_tables.cpp`:** render once, select the ruled grid, then map PDF words. In `auto`, check orientation per table and reuse words supported by ink. Column profiles can trigger OCR retries, not substitutions. `native` skips orientation probes, ink checks and OCR. Borderless detection is a C++ opt-in only, disabled in all installed tools. It calls core functions directly, keeps intermediate images in memory, and does not create a searchable PDF or launch stage executables.
- **Detailed debug — `src/debug/trace_pdf.cpp`:** both positional and protocol debug runs observe the fast pipeline with one worker. It writes the PDF views listed in `docs/reference/debug-report.md` and streams `report.json` by source page in `output/debug/<stem>/`. Capture physical cell identities during export, not from positions in ragged rows. Publish `20_result.json` last with the fast `write_result` serializer. Keep these diagnostics private.
- **Processing layers:** `src/image/` owns pixel transforms and shared line geometry; `src/pdf/` handles PDF wrappers and Cairo raster output; `src/ocr/` recognizes text and builds text layers; `src/tables/` selects pages and reconstructs ruled cells; `src/io/` owns publication, shell-free subprocesses, and the machine protocol.

### Contracts to preserve

- Fast processing serializes access to the shared Poppler document and converts the borrowed BGR render to owned grayscale before its owner dies. Read PDF words under the same mutex only after finding cells, except for eligible rejected pages in the C++ borderless fallback. OCR engines are lazy, worker-local, and reused, never shared concurrently. All futures are joined before propagating failure or writing JSON; output remains source ordered.
- JSON `page` is the **1-based retained-page index**, not the original PDF page number. Page selection does not guarantee exportable cells. The fast CLI emits `[]` for no tables. Do not serialize after an extraction failure. A write failure may truncate stdout.
- Standalone transforms normally use `CV_8UC3` BGR. Contrast returns grayscale. Fast processing uses `CV_8UC1` after rendering. Geometry masks use top-left pixel coordinates; OCR/export word boxes use top-left PDF points (`pixels * 72 / dpi`). Words and images must refer to the same transformed frame and DPI. Tesseract bounding boxes already include the recognition rectangle offset.
- Shared `line_detection::detect/rasterize` exposes centerlines and stroke thickness; rasterization is geometry-only, not ink recovery. Consumer-specific line erasure/repair belongs outside this shared contract.
- Export reconstructs enclosed rectangular ruled cells, assigns each word to its greatest-overlap cell, and omits outside text. Tables may be ragged: there is no rectangular padding or rowspan/colspan metadata. Standalone `pdf_extract_tables_from_text_layer` reads existing PDF text; it does not perform OCR.
- The fast CLI accepts absolute or relative input paths. Other positional CLIs require relative input paths; outputs are relative to the process working directory. File publication is no-overwrite, using hard links, including protection against existing symlink entries. The fast path does not use or check `output/`.

## JSON protocol

Every executable supports the version-1 JSON adapter in `src/io/cli_protocol.cpp`. It validates operation-specific options, claims a single-use workspace with `.cli-protocol`, stages the absolute input as `input/document.pdf`, and runs the same executable in positional mode with that workspace as cwd. Debug returns the trace report, final PDF and table array as `artifacts.report`, `artifacts.pdf` and `artifacts.json`. Keep stdout to one response envelope: worker diagnostics go to stderr and fast JSON is captured as `result.json`.

`hasTables` is operation-dependent: the detector checks for a filtered PDF, debug checks `retainedPages` in the report, and fast/export check for nonempty exported data. No-table detection can succeed without an output artifact.

When adding options or operations, update more than the CLI adapter. Update positional parsing, core validation, allowed protocol options, argument mapping, output files and response fields together. Update affected clients in their own repositories.

## Documentation languages

Use plain English as the primary language and natural, concise Russian for translations. Update both languages together. Pair `README.md` with `README.ru.md` at the root and in `tests/`. Mirror all English pages under `docs/` in `docs/ru/` with the same file names. Put a link to the matching page directly below each title. Link to other pages in the reader's language, including translated heading anchors.

Keep commands, CLI flags, JSON keys and fenced examples identical. Share images, PDFs, JSON and benchmark data. Do not edit the generated benchmark reports or the `benchmark:start` / `benchmark:end` blocks by hand. Run `make -C ../benchmark sync` from the library checkout after verifying the export. Check the documentation with `docker run --rm --network none -v "$PWD:/project:ro" -w /project pdf-tools:dev-build python3 -I scripts/check-docs.py` using the test build image.

## Where to look

Read only the material relevant to the change. Use the source for implementation details and the tests for expected behavior.

- User workflows: `docs/README.md` and `docs/getting-started/quickstart.md`. Keep user guides task-focused in both languages. Architecture and trade-offs: `docs/development/architecture.md` and `docs/development/decisions/README.md`.
- CLI protocol: `docs/reference/json-protocol.md`. OCR and JSON: `docs/development/algorithms.md` and `docs/reference/json-output.md`.
- Diagnostics: `docs/reference/debug-report.md` and `docs/development/measurement.md`. Quality and performance procedures: `docs/development/quality.md` and `docs/development/performance.md`. Use `docs/development/experiments/` for past results, not current guarantees.
