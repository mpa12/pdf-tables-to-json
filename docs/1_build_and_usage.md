# Run the command-line tools

[Start here](0_start_here.md) · [Install a package](../README.md#install-the-cli) · [Embed in C++](cpp.md) · [Build and test changes](10_contributing.md)

For a PDF with visible cell borders, start with `pdf_extract_tables`. You do not need to prepare the PDF or create a text layer first. Use the installed command below or [run it in Docker](#docker).

## End-to-end extraction

```sh
pdf_extract_tables input.pdf
```

The command writes a [JSON array](9_pdf_extract_tables_from_text_layer.md#output-contract) to stdout. To save it, use `pdf_extract_tables input.pdf > tables.json` with a **new filename**. The shell truncates an existing file before extraction starts. Check the exit code before reading the file.

| Input or goal | Command |
|---|---|
| Scan, searchable PDF or a mix | `pdf_extract_tables input.pdf` |
| Never use OCR, even on image-only pages | `pdf_extract_tables input.pdf --text-mode native` |
| Process one page at a time | `pdf_extract_tables input.pdf 1` |
| Check the installed version | `pdf_extract_tables --version` |

`auto` checks PDF words against visible marks and uses OCR when needed. `native` trusts mapped words without that check. Both modes look for the same borders, but only `auto` checks the reading direction of each table. See [the same scan in both modes](0_start_here.md#read-the-result).

### Call from another program

For an array without intermediate files, use `pdf_extract_tables <input.pdf> [workers] [--text-mode auto|native]`. Pass the path as one argument without literal shell quotes. The path can be absolute or relative. Put the worker count (1–32, default 2) before the mode. Pass the flag and its value separately.

```sh
OMP_THREAD_LIMIT=1 pdf_extract_tables "/tmp/Example with spaces.pdf" 2 --text-mode auto
```

Read stdout and stderr concurrently. Never mix warnings from stderr into the UTF-8 array on stdout. Exit code `0` and a complete array mean success, even for `[]`. Code `2` means incorrect usage, such as a missing mode value. Code `1` covers invalid values and processing or write errors. Discard stdout on any failure: a write error can leave a partial array.

`--version` takes no input and prints the project version, not the protocol or OCR model version. For structured errors or custom file destinations, use the [JSON protocol](3_cli_json_protocol.md).

### CPU and memory

Set `OMP_THREAD_LIMIT=1` **in the child environment before launch** to prevent Tesseract from starting additional OpenMP threads per worker. Without it, the OpenMP runtime defaults apply. The fast CLI disables internal OpenCV parallelism. With `2` workers, at most two pages run concurrently, each with a separate lazy `rus+eng` OCR engine. A single-page PDF uses one worker. Run one PDF at a time to avoid multiplying this cost.

This limits parallel work, not the total number of OS threads, CPU percentage or memory. Page images and OCR engines consume memory per active worker; results accumulate until output. Use external CPU/memory limits and a caller timeout if hard bounds are needed.

## Debug pipeline

Run `pdf_extract_tables_debug input.pdf` for a [visual trace](debugging.md) of the one-worker extractor. Use `--legacy` only to inspect the separate file tools. The two paths can produce different text.

### Debug report

Use [the report fields and worked example](debugging.md#debug-report) to match original pages and physical cells to exported values.

### Legacy debug pipeline

The [legacy command](debugging.md#legacy-debug-pipeline) runs six programs and saves each intermediate PDF. This is the debug mode used by protocol v1.

## Positional command reference

Except for `pdf_extract_tables`, input paths below must be relative to the process working directory. File output directories are created as needed. Except for the debug trace, PDF outputs retain the input filename; JSON outputs replace its extension with `.json`.

| Command | Optional arguments | Default output directory |
|---|---|---|
| `pdf_enhance_contrast input.pdf` | `threshold` (0–255; 180) | `output/contrast_docs` |
| `pdf_denoise input.pdf` | `max_area` (1–1000; 4), `threshold` (1–255; 245) | `output/denoise_docs` |
| `pdf_deskew input.pdf` | none | `output/rotated_docs` |
| `pdf_highlight_lines input.pdf` | none | `output/red_lines` |
| `pdf_filter_table_pages input.pdf` | none | `output/detect_tables_docs` |
| `pdf_add_text_layer input.pdf` | languages (`rus+eng`) | `output/text_layer_docs` |
| `pdf_extract_tables_from_text_layer input.pdf` | none | `output/json_docs` |
| `pdf_extract_tables input.pdf` | workers (1–32; 2), then `--text-mode auto` (default) or `--text-mode native` | stdout only |
| `pdf_extract_tables_debug input.pdf` | `--text-mode auto` (default) or `--text-mode native` | `output/debug/input/` |
| `pdf_extract_tables_debug --legacy input.pdf` | none | legacy stage directories above |

Legacy tools generally log progress to stdout and errors/warnings to stderr; only `pdf_extract_tables` promises an array on stdout. Wrong positional argument counts return 2; caught processing/validation exceptions return 1; success returns 0. For structured errors, configurable output destinations, and absolute paths across all tools use [protocol mode](3_cli_json_protocol.md), not log parsing.

Use fresh directories for separate runs. The tools refuse to replace files, including symlinks. **Keep the original PDF:** contrast, denoising, deskew, highlighting and page filtering produce raster pages without the original searchable text, links or forms.

## Docker

From the repository root, put `input.pdf` in the checkout and choose a new output name. Check the extraction exit code before stopping the service.

```sh
LOCAL_UID=$(id -u) LOCAL_GID=$(id -g) docker compose up -d --build
docker compose exec -T pdf-tools pdf_extract_tables input.pdf > tables.json
```

After checking the result, stop the service with:

```sh
docker compose down
```

The host shell writes `tables.json`.

Compose mounts the project at `/project` and names the image, container and service `pdf-tools`. The default UID and GID are `1000:1000`. The container waits for commands and exposes no port.

The Docker build compiles, runs CTest, and installs all nine executables. It requires package/model download access. The final image contains runtime dependencies and models, not the compiler or tests. Rebuild after source changes; the source mount does not rebuild installed executables.

## Native Debian package

Use the [release installer](../README.md#install-the-cli) on Debian 12 or Ubuntu 24.04 amd64. For local packages and CI artifacts, see [packaging](11_packaging.md).

## Build and runtime requirements

For local development, start with the [Docker build and checks](10_contributing.md). The native commands below describe the underlying toolchain. You need C++17 and CMake 3.16 or later. CMake uses pkg-config to find OpenCV, Poppler C++, Cairo, Tesseract and Leptonica. It also looks for nlohmann JSON and threads.

The tools target Linux. They use POSIX APIs to start child processes and `/proc/self/exe` to find executables in protocol and legacy debug modes.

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
```

For the full test suite, follow the [native CTest instructions](11_packaging.md#build-locally). Exact OCR checks require the pinned models, not the distribution defaults.

Tests use GoogleTest and GoogleMock, with individual cases discovered by CTest. These dependencies are only required with `BUILD_TESTING=ON` (the default) and are not installed into the runtime image. See [test commands and conventions](../tests/README.md).

Executables are written to `build/bin/`. Optional installation:

```sh
cmake --install build --prefix "$HOME/.local"
```

The installer provides executables, not a C++ SDK. It does not install headers or export CMake targets.

- **OCR:** Install models for the languages you request. Docker and package tests share the [pinned Russian and English `tessdata_best` models](../scripts/fetch-ocr-models.sh). Other versions may produce different text.
- **Text layers and legacy debugging:** Put `qpdf` on `PATH` for `pdf_add_text_layer` and `pdf_extract_tables_debug --legacy`. Fast extraction and its default debug trace do not run `qpdf`.

## Calling C++ directly

See the [CMake and C++ example](cpp.md) for file and in-memory extraction.

## Code style checks

Use the [Docker formatting check](10_contributing.md#formatting) before building C++ changes. It needs no configured build.

## Tests

See [build and test](10_contributing.md#build-and-test) for Docker commands and the [test suite guide](../tests/README.md) for labels.
