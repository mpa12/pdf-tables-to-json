# Selecting pages with ruled tables

[Start here](0_start_here.md) · [Build guide](1_build_and_usage.md) · [Table export](9_pdf_extract_tables_from_text_layer.md)

`pdf_filter_table_pages` keeps pages that contain shapes resembling table cells. It does not crop tables, extract text, return cells or check whether a rectangle is actually a table.

## Usage and API

```sh
./build/bin/pdf_filter_table_pages input.pdf
```

Use a relative input path. The command saves matching pages in their original order to `output/detect_tables_docs/input.pdf`. It takes no other positional arguments and never overwrites the output.

If no pages match, the command succeeds without saving a PDF. The output directory may still exist. [Protocol mode](3_cli_json_protocol.md) returns `status: "ok"`, `hasTables: false` and an empty artifacts object. It creates no file at the requested destination.

Header: [`src/tables/pdf_filter_table_pages.h`](../src/tables/pdf_filter_table_pages.h).

- `parsing::detect_tables_pdf::has_table(image)` returns a boolean for a BGR page image.
- `process_pdf(input)` renders and filters a PDF.

## Algorithm

1. Render each page at 300 DPI.
2. Detect line geometry with a minimum horizontal/vertical projection of 2% of the respective page dimension, inclusive.
3. Rasterize centerlines and average thickness into a geometric mask, without dilation or unrelated source ink.
4. Examine interior contours representing closed regions.
5. Accept a region if its simplified outline is a convex quadrilateral, each interior side is at least 20 pixels, and all angles are within 10° of a right angle.

One matching rectangle keeps the whole page, even if the rectangle is tilted. Disconnected lines don’t qualify just because a rectangle fits around them.

## Relationship to extraction

`pdf_extract_tables` calls `has_table` and skips OCR on pages that fail the check. `pdf_extract_tables_debug` writes the selected pages to a PDF, then runs OCR and export on that file.

Both pipelines number the pages they keep, starting at 1. If the detector keeps only source pages 3 and 7, their JSON `page` values are 1 and 2.

Detection and export use different checks. A decorative border or tilted frame can pass detection but produce no table or a single unwanted cell.

- In detection and debug mode, `hasTables` means the detector kept at least one page.
- In `pdf_extract_tables` and `pdf_extract_tables_from_text_layer`, `hasTables` means the output array contains at least one table.

## Limitations and errors

Borderless tables, tiny cells, pale rules, large gaps, and perspective distortion are not handled reliably. A page border can be a false positive. This is not a classifier trained on table content.

Selected pages are rewritten as raster PDFs, without labels. Their original text layers, vector objects, and interactive structure are not preserved as such; physical dimensions follow rounding at 300 DPI. Use OCR afterward if text extraction is needed.

Unreadable/invalid/locked PDFs, rendering failures, output conflicts, and write failures are errors; finding no rectangles is not. The source remains unchanged.

## Tests

[`tests/integration/test_pdf_filter_table_pages.cpp`](../tests/integration/test_pdf_filter_table_pages.cpp) generates blank pages, rectangles, grids, skewed and broken shapes, disconnected lines, and multipage PDFs. It checks selection/order, no-output behavior, and output/path validation without requiring an external document.

```sh
ctest --test-dir build -R '^pdf_filter_table_pages\.' --output-on-failure
```
