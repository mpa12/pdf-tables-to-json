# Run the command-line tools

**English** · [Русский](../ru/reference/cli.md)

[Start here](../getting-started/quickstart.md) · [Install a package](../getting-started/installation.md#install-the-cli) · [Embed in C++](../integration/cpp.md) · [Build and test changes](../development/contributing.md)

For a PDF with visible cell borders, start with `pdf_extract_tables`. You do not need to prepare the PDF or create a text layer first. Use the installed command below or [run it in Docker](../getting-started/installation.md#docker).

## End-to-end extraction

```text
pdf_extract_tables <input.pdf> [workers] [--text-mode auto|native]
```

| Argument | Default | Meaning |
|---|---|---|
| `input.pdf` | Required | Absolute or relative path to one PDF |
| `workers` | `2` | Pages to process concurrently, from 1 to 32. Put this number before `--text-mode`. |
| `--text-mode` | `auto` | Pass `auto` or `native` as a separate argument. |

### Examples

The command writes a [JSON array](json-output.md#output-contract) to stdout. To save it, use `pdf_extract_tables input.pdf > tables.json` with a **new filename**. The shell truncates an existing file before extraction starts. Check the exit code before reading the file.

| Input or goal | Command |
|---|---|
| Scan, searchable PDF or a mix | `pdf_extract_tables input.pdf` |
| Never use OCR, even on image-only pages | `pdf_extract_tables input.pdf --text-mode native` |
| Process one page at a time | `pdf_extract_tables input.pdf 1` |
| Check the installed version | `pdf_extract_tables --version` |

### Text modes

| Behavior | `auto` (default) | `native` |
|---|---|---|
| Find bordered cells and read PDF words | Yes | Yes |
| Check PDF words against visible marks | Yes | No |
| Check the reading direction of each table | Yes | No |
| Use Russian and English OCR when needed | Yes | No |

See [the same scan in both modes](../examples/README.md#scanned-balance-sheet).

### Exit codes

| Code | Meaning |
|---|---|
| `0` | Success. A complete array can be empty (`[]`). |
| `1` | Invalid value, processing failure or output error. |
| `2` | Incorrect command usage, such as a missing mode value. |

### Call from another program

For an array without intermediate files, run `pdf_extract_tables` directly. Pass the path as one argument without literal shell quotes. Here is the equivalent shell command:

```sh
OMP_THREAD_LIMIT=1 pdf_extract_tables "/tmp/Example with spaces.pdf" 2 --text-mode auto
```

Read stdout and stderr concurrently. Never mix warnings from stderr into the UTF-8 array on stdout. Check the [exit code](#exit-codes) before parsing. Discard stdout on any failure: a write error can leave a partial array.

`--version` takes no input and prints the project version, not the protocol or OCR model version. For structured errors or custom file destinations, use the [JSON protocol](json-protocol.md).

### CPU and memory

Set `OMP_THREAD_LIMIT=1` **in the child environment before launch** to prevent Tesseract from starting additional OpenMP threads per worker. Without it, the OpenMP runtime defaults apply. The fast CLI disables internal OpenCV parallelism. With `2` workers, at most two pages run concurrently, each with a separate lazy `rus+eng` OCR engine. A single-page PDF uses one worker. Run one PDF at a time to avoid multiplying this cost.

This limits parallel work, not the total number of OS threads, CPU percentage or memory. Page images and OCR engines consume memory per active worker; results accumulate until output. Use external CPU/memory limits and a caller timeout if hard bounds are needed.

## Debug pipeline

Run `pdf_extract_tables_debug input.pdf` for a [visual trace](../guides/visual-debugging.md) of the one-worker extractor. The [JSON protocol](json-protocol.md#response) runs the same trace.

### Debug report

Use [the report fields and worked example](debug-report.md#debug-report) to match original pages and physical cells to exported values.

## Positional command reference

Except for `pdf_extract_tables`, input paths below must be relative to the process working directory. File output directories are created as needed. Except for the debug trace, PDF outputs retain the input filename; JSON outputs replace its extension with `.json`.

| Command | Optional arguments | Default output directory |
|---|---|---|
| [`pdf_extract_tables input.pdf`](#end-to-end-extraction) | `workers` (1–32; 2), then `--text-mode auto` (default) or `--text-mode native` | stdout only |
| [`pdf_extract_tables_debug input.pdf`](../guides/visual-debugging.md) | `--text-mode auto` (default) or `--text-mode native` | `output/debug/input/` |
| [`pdf_enhance_contrast input.pdf`](../guides/contrast.md) | `threshold` (0–255; 180) | `output/contrast_docs` |
| [`pdf_denoise input.pdf`](../guides/denoise.md) | `max_area` (1–1000; 4), `threshold` (1–255; 245) | `output/denoise_docs` |
| [`pdf_deskew input.pdf`](../guides/deskew.md) | none | `output/rotated_docs` |
| [`pdf_highlight_lines input.pdf`](../guides/deskew.md#red-line-diagnostics) | none | `output/red_lines` |
| [`pdf_filter_table_pages input.pdf`](../guides/filter-pages.md) | none | `output/detect_tables_docs` |
| [`pdf_add_text_layer input.pdf`](../guides/text-layer.md) | languages (`rus+eng`) | `output/text_layer_docs` |
| [`pdf_extract_tables_from_text_layer input.pdf`](json-output.md#export-an-existing-text-layer) | none | `output/json_docs` |

Standalone file tools generally log progress to stdout and errors/warnings to stderr; only `pdf_extract_tables` promises an array on stdout. Wrong positional argument counts return 2; caught processing/validation exceptions return 1; success returns 0. For structured errors, configurable output destinations, and absolute paths across all tools use [protocol mode](json-protocol.md), not log parsing.

Use fresh directories for separate runs. The tools refuse to replace files, including symlinks. **Keep the original PDF:** contrast, denoising, deskew, highlighting and page filtering produce raster pages without the original searchable text, links or forms.
