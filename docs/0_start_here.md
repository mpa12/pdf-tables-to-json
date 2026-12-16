# Developer documentation

This library finds cells by their borders, reads the text with OCR and exports tables as JSON. Use your own files for paths like `input.pdf` and `tables.json`. You don’t need sample files from the repository.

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

- To get JSON directly, run `process_pdf`.
- To inspect the PDF after each stage, run `process_pdf_debug`. OCR results may differ from `process_pdf`.
- If the PDF already has readable text, run `tables_to_json`.

## Shared conventions

- Run build commands from the project root. Local executables are in `build/bin/`; installed and container executables can be invoked by name.
- With positional arguments, use **relative input paths**. Tools write files under the working directory. For protocol requests, use **absolute paths** and a new workspace.
- Tools never overwrite output files. If two inputs share a filename, use separate working directories or workspaces.
- Keep the original PDF. Converting pages to images removes text layers, vector data and interactive features.
- Empty detection is normally a successful result, not a processing error. Check the operation-specific output contract.
- The tools need visible table borders. Check the results for missing or damaged borders, merged cells and OCR errors.

See the [project overview](../README.md) for a shorter introduction. Detailed commands and test groups are maintained in the [build guide](1_build_and_usage.md).
