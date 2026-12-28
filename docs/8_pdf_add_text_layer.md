# Read text from a scan

[Start here](0_start_here.md) · [Architecture](2_architecture.md) · [Table export](9_pdf_extract_tables_from_text_layer.md)

For **table values**, run `pdf_extract_tables input.pdf`. It can read a scanned cell next to a cell with selectable text. For a **searchable PDF**, use [the text-layer command](#cli-and-file-api) instead. You do not need to run both.

## Fast cell preparation

Suppose a price looks like `-12,50` but selecting it copies `12,50`. The minus sign may be a separate drawing. Trusting the text layer would silently reverse the sign.

In `auto` mode, the extractor compares the boxes around PDF words with the visible marks inside each cell. A detached mark to the left can trigger OCR even when the words cover almost all the ink. The extractor keeps reliable words and skips confirmed blanks. Where words are missing or incomplete, it reads the cell image instead. If a cell seems empty, it can also look for faint text in the original grayscale image.

This check cannot detect every wrong digit inside a plausible word box. Use [the trace](debugging.md#trace-files) to compare the original in 01, the cleaned image in 13 and the text source in 14. `--text-mode native` bypasses both ink checks and OCR.

### Border profiles

A thick border can look like `|`. Removing too wide a strip can erase a nearby digit. The cleaner follows the local width of confirmed borders and leaves the grid itself unchanged. A character touching a border can still lose strokes. Compare files 12 and 13 if this happens. See the [border cleanup experiment](experiments/borders.md).

### Selective cell retries

A doubtful reading can get up to two more attempts using different crops or thresholds. A higher confidence alone does not guarantee a better value. File 16 shows the first reading, 17 shows confidence and 18 shows which attempt won. Compare the winner with the original, not just the score.

### Logical column profiles

If a column usually contains numbers, `1O2` may deserve another look. It might also be a valid product code. Neighbors can prompt another OCR attempt but cannot replace `O` with `0`. The comparison uses the [physical grid](9_pdf_extract_tables_from_text_layer.md#logical-cell-ranges), not the position of a value in a row array. See [why retries must return actual readings](decisions/002-text-evidence.md).

### Scan artifact retries

A gray band crossing a character can change its shape. A band across blank paper is not enough to trigger a retry. The worker compares the original and corrected grayscale crops when a band affects visible strokes. Both alternatives must support the change. The correction does not change the grid, the original PDF or trusted PDF text.

Compare files 01a–01c with 15a to see which cells actually got a retry. See [how to check a correction](experiments/grid.md#scan-artifact-checks).

## CLI and file API

With the [Compose service](10_contributing.md#development-environment) running, choose one command:

```sh
docker compose exec -T pdf-tools pdf_add_text_layer documents/input.pdf
# Alternative: English only, in a fresh workspace.
docker compose exec -T pdf-tools pdf_add_text_layer documents/input.pdf eng
```

Use a relative input path. Both examples write to `output/text_layer_docs/input.pdf`. The tool never overwrites an existing file.

Install the Tesseract models for the languages you select. The default is `rus+eng`. To read English alone, pass `eng`.

In protocol mode, set `options.languages` to one or more identifiers separated by `+`. Each identifier must contain at least one character. Use only ASCII letters, digits, and underscores.

[`text_layer_pdf_core`](../src/ocr/pdf_add_text_layer.h) provides `parsing::text_layer_pdf::process_pdf(input, languages = "rus+eng")`. It requires `qpdf` on `PATH`. The fast CLI links [cell recognition](../src/ocr/cell_recognition.h) directly and uses `rus+eng`. It has no language argument.

The tool reads text outside cells and each readable cell once. It adds invisible text over the original pages, including blank pages. It does not remove existing text: running it on a searchable PDF can duplicate words. Rewriting the PDF can invalidate a digital signature. Keep the original.

If the command fails, check the selected language models, `qpdf`, temporary disk space and whether the output already exists. For an image already in memory, use [the C++ API](cpp.md#images-in-memory).
