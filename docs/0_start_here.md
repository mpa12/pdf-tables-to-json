# Developer documentation

The library uses visible cell borders to find tables in PDFs. Fast extraction reuses PDF words when the ink supports them and runs Russian and English OCR where needed. It exports tables as JSON. In the examples, replace `input.pdf` with your own PDF and choose a new filename for `tables.json`.

## Contents

| Chapter | Guide | Purpose |
|---|---|---|
| 1 | [Build and usage](1_build_and_usage.md) | Build, run, or embed the C++ code |
| 2 | [Architecture](2_architecture.md) | Understand modules, coordinates, and pipeline behavior |
| 3 | [CLI JSON protocol](3_cli_json_protocol.md) | Integrate from another language or isolate concurrent jobs |
| 4 | [Contrast](4_pdf_enhance_contrast.md) | Remove pale backgrounds |
| 5 | [Denoising](5_pdf_denoise.md) | Remove small isolated marks |
| 6 | [Deskewing and line visualization](6_pdf_deskew_and_pdf_highlight_lines.md) | Correct skew or inspect detected lines |
| 7 | [Table-page detection](7_pdf_filter_table_pages.md) | Select pages containing ruled regions |
| 8 | [OCR and text layers](8_pdf_add_text_layer.md) | Recognize text or create a searchable PDF |
| 9 | [Table export](9_pdf_extract_tables_from_text_layer.md) | Reconstruct cells and understand the output schema |
| 10 | [Contributing](10_contributing.md) | Set up development, run checks, and prepare pull requests |
| 11 | [Debian packaging](11_packaging.md) | Build, install, and distribute native Debian packages |
| 12 | [Quality measurements](12_quality.md) | Read page and OCR diagnostics and distinguish stability from accuracy |
| 13 | [Performance](13_performance.md) | Compare wall time, peak memory and output across worker counts |

For PHP and Laravel integration, see the [PHP binding](https://github.com/mpa12/pdf-tables-to-json-php).

See the [contributor guide](10_contributing.md) for Docker builds, tests, formatting, [local analysis](10_contributing.md#local-analysis) and C++ conventions.

## Choose a command

- To get JSON directly, run `pdf_extract_tables`.
- To inspect extraction, run [`pdf_extract_tables_debug input.pdf`](1_build_and_usage.md#debug-pipeline). It writes 19 PDFs, the ordinary JSON result and a [diagnostic report](1_build_and_usage.md#debug-report). Use `--legacy` for the separate tools.
- If the PDF already has readable text, run `pdf_extract_tables_from_text_layer`.

## Shared conventions

- Run build commands from the project root. Local executables are in `build/bin/`; installed and container executables can be invoked by name.
- The fast CLI accepts absolute and relative paths. Other positional tools require **relative input paths** and write files under the working directory. For protocol requests, use **absolute paths** and a new workspace.
- Tools refuse to overwrite files they create. If two inputs share a filename, use separate working directories or workspaces. When you redirect stdout with `>`, the shell clears any existing destination before the tool starts.
- Keep the original PDF. Converting pages to images removes text layers, vector data and interactive features.
- Check the exit code first. On success (code `0`), `pdf_extract_tables` prints `[]` if it exports no tables. If no pages match, `pdf_filter_table_pages` saves no PDF.
- The tools need visible table borders. Check the results for missing or damaged borders, merged cells and OCR errors.

See the [project overview](../README.md) for a shorter introduction. Detailed commands and test groups are maintained in the [build guide](1_build_and_usage.md).
