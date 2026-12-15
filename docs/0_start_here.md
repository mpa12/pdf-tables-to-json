# Developer documentation

This library extracts ruled tables from PDFs using image preprocessing, geometric cell detection, and OCR. These guides describe the current interfaces and implementation, independently of any sample document. Example paths such as `input.pdf` and `tables.json` refer to files supplied by the caller; no repository PDF or JSON fixture is required.

## Contents

| Chapter | Guide | Purpose |
|---|---|---|
| 1 | [Build and usage](1_build_and_usage.md) | Build, run, or embed the C++ code |
| 2 | [Architecture](2_architecture.md) | Understand modules, coordinates, and pipeline behavior |
| 3 | [CLI JSON protocol](3_cli_json_protocol.md) | Integrate from another language or isolate concurrent jobs |
| 4 | [Contrast](4_contrast.md) | Remove pale backgrounds |
| 5 | [Denoising](5_denoising.md) | Remove small isolated marks |
| 6 | [Deskewing and line visualization](6_deskewing_and_line_visualization.md) | Correct skew or inspect detected lines |
| 7 | [Table-page detection](7_table_page_detection.md) | Select pages containing ruled regions |
| 8 | [OCR and text layers](8_ocr_and_text_layers.md) | Recognize text or create a searchable PDF |
| 9 | [Table export](9_table_export.md) | Reconstruct cells and understand the output schema |
| 10 | [Contributing](10_contributing.md) | Set up development, run checks, and prepare pull requests |
| 11 | [Debian packaging](11_packaging.md) | Build, install, and distribute native Debian packages |

For PHP and Laravel integration, see the [PHP binding](https://github.com/mpa12/pdf-tables-to-json-php).

For development setup, tests, formatting, and pull requests, see the [contributor guide](10_contributing.md).

Use `process_pdf` for end-to-end JSON extraction, `process_pdf_debug` for intermediate artifacts, and `tables_to_json` when the PDF already contains usable text. The debug path is diagnostic, not a byte-identical reference for fast-mode OCR.

## Shared conventions

- Run build commands from the project root. Local executables are in `build/bin/`; installed and container executables can be invoked by name.
- Positional CLI arguments use **relative input paths** and write under the current working directory. Protocol requests use **absolute paths** and a fresh workspace.
- Standalone file outputs are not overwritten. Different inputs with the same filename can collide; use separate working directories or protocol workspaces.
- Raster preprocessing is destructive to PDF structure: text layers, vector objects, and interactive features are not retained as such. Keep the source PDF.
- Empty detection is normally a successful result, not a processing error. Check the operation-specific output contract.
- Algorithms target visible ruled tables, not arbitrary document layout. Borderless tables, damaged borders, OCR mistakes, and merged cells require application-level validation.

See the [project overview](../README.md) for a shorter introduction. Detailed commands and test groups are maintained in the [build guide](1_build_and_usage.md).
