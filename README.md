# pdf-tables-to-json

**pdf-tables-to-json** is a C++ library for extracting tables from PDF documents and converting them to JSON. It combines image preprocessing, table detection, text recognition, and cell reconstruction into a single pipeline.

The library processes page images and uses OCR, making it suitable for scanned documents as well. Its main entry point is the `process_pdf` utility: it accepts a PDF and writes an array of tables to stdout without creating intermediate files.

## Features

- Page preprocessing: contrast enhancement, noise removal, and deskewing.
- Detection of pages containing tables and extraction of their cells.
- Russian and English text recognition with Tesseract.
- JSON table export preserving page order.
- In-memory page processing with a configurable number of parallel workers.
- Debug mode that saves intermediate PDFs and the final JSON.
- Standalone CLI utilities for running individual processing stages.

## PHP and other language bindings

The PHP package is located in [`bindings/php`](bindings/php/README.md). It runs the C++ utilities as separate processes and provides methods for all nine operations. It requires PHP, Composer dependencies, and the project's installed binaries with their system libraries and OCR models. Composer does not install the native runtime.

The shared [CLI JSON protocol](docs/3_cli_json_protocol.md) separates the bindings interface from text logs. PHP uses the same protocol that can be used from Python, Node.js, Go, and other languages. Legacy positional CLI invocations continue to work.

PHP and the binaries must share a filesystem environment: file paths must be accessible to the child process. When using Docker, place the PHP worker and native programs in the same image; the PHP package does not invoke `docker exec` itself.

## Quick start

### Native Debian package (without Docker)

The project can build a `pdf-tables-to-json` `.deb` package containing the native
CLI utilities. The initial CI package target is **Ubuntu 24.04 amd64**.
Once you have downloaded a package for that system:

```bash
sudo apt install ./pdf-tables-to-json_0.1.0_amd64.deb
process_pdf documents/1.pdf
```

System libraries, fonts, and Russian/English OCR models are resolved by `apt`.
The PHP wrapper is installed separately; configure its binary directory as
`/usr/bin`. Distribution OCR models may differ from the Docker models.

See [building and distributing packages](docs/packaging.md) for local CPack
commands, GitHub Actions artifacts, and publishing to GitHub Releases.

### Docker

```bash
LOCAL_UID=$(id -u) LOCAL_GID=$(id -g) docker compose up -d --build
docker compose exec -T pdf-tools process_pdf documents/1.pdf
```

The result is JSON on stdout. To save it to a file:

```bash
docker compose exec -T pdf-tools process_pdf documents/1.pdf > result.json
```

Stop the container when finished:

```bash
docker compose down
```

Compose uses an image and container named `pdf-tools`. The current project directory is mounted as `/project`, so input PDFs can be placed in `documents/`.

The image build runs CMake and all CTest tests. The first build requires access to Debian repositories and downloads the pinned version of the `tessdata_best` models from GitHub.

### Local build

The following dependencies are required on Debian Bookworm:

```text
g++ cmake make pkg-config libopencv-dev libpoppler-cpp-dev libcairo2-dev
nlohmann-json3-dev libtesseract-dev libleptonica-dev tesseract-ocr-rus
tesseract-ocr-eng fonts-dejavu-core qpdf
```

Build the project and run the tests:

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 2
ctest --test-dir build --output-on-failure
```

Convert a PDF to JSON:

```bash
./build/bin/process_pdf documents/1.pdf
```

Binaries are located in `build/bin/`. For reproducible OCR results, use the same `tessdata_best` models pinned in the Dockerfile: system-provided models may produce different text.

## Code style checks

PHP uses Laravel Pint (Laravel preset); C++ uses clang-format **14**, configured
in `.clang-format`. These check formatting, not semantic bugs or type safety.
Install clang-format 14 using your system package manager and PHP development
dependencies with `composer --working-dir=bindings/php install`.

Run checks from the repository root (nonzero exit status on violations):

```bash
composer --working-dir=bindings/php lint
cmake -P cmake/Format.cmake
```

Apply formatting explicitly:

```bash
composer --working-dir=bindings/php format
cmake -DFIX=ON -P cmake/Format.cmake
```

Pint checks PHP sources, configuration, and tests, excluding `vendor` by default.
The C++ script checks `.cpp` and `.h` files in `apps`, `src`, and `tests`, never
build directories. It needs no configured build or PDF dependencies. If the
executable is not on PATH, pass `-DCLANG_FORMAT=/path/to/clang-format-14` before `-P`.
For an already configured build, the equivalent CMake targets are `lint-cpp`
and `format-cpp`, for example `cmake --build build --target lint-cpp`.

## Usage

### PDF-to-JSON conversion

```bash
process_pdf documents/1.pdf
```

Two page workers are used by default. Pass the worker count as the second argument, from 1 to 32:

```bash
process_pdf documents/1.pdf 4
```

`process_pdf` calls shared library functions directly, without launching helper CLI programs. Each page is rendered once, and intermediate images remain in memory.

**Output behavior:**

- The final table array is written to stdout. If no tables are found, the output is `[]`.
- Results are collected in the order of the original pages.
- The `page` field numbers only the retained pages containing tables, starting at 1. It is not the page number in the original PDF.
- Informational messages and warnings are suppressed. Only errors that interrupt execution are written to stderr.
- If page processing fails, no JSON is written and the program exits with a nonzero status.

Use redirection to save the result:

```bash
process_pdf documents/1.pdf > result.json
```

The shell creates the file, not the library. The `>` operator overwrites an existing file; if processing fails, the file may remain empty. Check the exit status.

### Debug mode

```bash
process_pdf_debug documents/1.pdf
```

The debug pipeline runs individual utilities sequentially, saving intermediate PDFs and the final table JSON in `output/json_docs/`. It prints stage information to help identify where the result changes.

`process_pdf_debug` looks for helper programs alongside its own executable, not in PATH. If no tables are found, processing stops after table detection, without OCR or JSON generation.

Existing results are not overwritten: all output paths are checked for conflicts before the first stage. To run again, use a different input filename or deliberately move the previous results. This restriction does not apply to `process_pdf`: it neither checks nor modifies files in `output/`.

## How the library works

Within each page, stages run in a fixed order:

1. **Contrast enhancement** — prepare the image for further processing.
2. **Noise removal** — remove small artifacts.
3. **Deskewing** — correct page rotation.
4. **Table detection** — select pages for recognition.
5. **OCR** — recognize text within cells.
6. **Table extraction** — produce the JSON result.

In fast mode, different pages are processed in parallel, but access to the shared PDF during rendering is serialized. Each worker has its own OCR engine; images for all pages are not loaded at once.

The worker count limits the number of pages processed concurrently, but does not impose a hard memory limit. Large pages may require substantial RAM; start with two workers.

Fast and debug modes share algorithms, but byte-for-byte identical OCR output is not guaranteed. Fast mode does not re-render intermediate PDFs and obtains word coordinates directly from OCR. Debug mode overlays invisible text on the image, uses balanced region merging, and extracts data from the PDF text layer. Processing speed depends on the document and hardware.

## Standalone tools

In addition to the main pipeline, utilities are available for individual stages:

| Command | Arguments after the command name | Output |
|---|---|---|
| `contrast_pdf` | PDF `[threshold]` | `output/contrast_docs` |
| `denoise_pdf` | PDF `[max_area] [threshold]` | `output/denoise_docs` |
| `rotate_pdf` | PDF | `output/rotated_docs` |
| `detect_tables_pdf` | PDF | `output/detect_tables_docs` |
| `red_lines_pdf` | PDF | `output/red_lines/` |
| `text_layer_pdf` | PDF `[rus+eng]` | `output/text_layer_docs` |
| `tables_to_json` | PDF | `output/json_docs` |
| `process_pdf` | PDF `[workers]` | JSON on stdout, no files created |
| `process_pdf_debug` | PDF | Intermediate PDFs and `output/json_docs` |

Input paths must be relative. All file output paths are resolved against the current working directory, not the source directory. Existing results from individual tools are not overwritten.

## Project structure

Library logic is located in `src/`, and CLI entry points are in `apps/`.

| Directory | Purpose |
|---|---|
| `src/image` | Line detection, deskewing, contrast enhancement, noise removal, and line highlighting |
| `src/pdf` | PDF processing and a shared Cairo writer for grayscale/BGR images |
| `src/ocr` | Cell-level OCR and text layer merging |
| `src/tables` | Selection of pages containing tables and JSON cell export |
| `src/pipeline` | In-memory page pipeline and subprocess-based debug pipeline |
| `src/io` | Shell-free subprocess execution, temporary files with RAII cleanup, and output publication without overwriting |
| `apps` | CLI argument parsing, usage messages, and error handling |
| `tests` | Tests for tools, line detection, and I/O |
| `documents` | Input PDFs |
| `output` | Results from standalone tools and the debug pipeline |
| `docs` | Detailed descriptions of algorithms, parameters, and limitations |

Tool implementations are isolated in `parsing::<CLI name>` namespaces. The shared detector uses the `line_detection` namespace.

Tests include headers and link against libraries rather than including `.cpp` files. They generate synthetic PDFs in temporary directories, so files from `documents/` are not required. The debug pipeline test uses adjacent built binaries rather than the installed version.

## Documentation

- [General guide](docs/1_build_and_usage.md)
- [Text recognition and text layers](docs/8_ocr_and_text_layers.md)
- [Extracting tables to JSON](docs/9_table_export.md)
