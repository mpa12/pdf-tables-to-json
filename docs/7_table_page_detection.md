# Selecting pages with ruled tables

[Start here](0_start_here.md) · [Build guide](1_build_and_usage.md) · [Table export](9_table_export.md)

`detect_tables_pdf` is a geometric **page filter**. It does not extract text, return cell data, crop tables, or determine whether a rectangle is semantically a table.

## Usage and API

```sh
./build/bin/detect_tables_pdf input.pdf
```

The input must be relative to the working directory. Retained pages are saved to `output/detect_tables_docs/input.pdf`, in their original order. Existing output is not replaced. There are no positional tuning options.

If no pages qualify, the command succeeds without creating an output PDF. The output directory may still exist. In [protocol mode](3_cli_json_protocol.md), this is `status: "ok"`, `hasTables: false`, and an empty artifacts object; even a requested destination is not created.

Header: [`src/tables/detect_tables_pdf.h`](../src/tables/detect_tables_pdf.h).

- `parsing::detect_tables_pdf::has_table(image)` returns a boolean for a BGR page image.
- `process_pdf(input)` renders and filters a PDF.

## Algorithm

1. Render each page at 300 DPI.
2. Detect line geometry with a minimum horizontal/vertical projection of 2% of the respective page dimension, inclusive.
3. Rasterize centerlines and average thickness into a geometric mask, without dilation or unrelated source ink.
4. Examine interior contours representing closed regions.
5. Accept a region if its simplified outline is a convex quadrilateral, each interior side is at least 20 pixels, and all angles are within 10° of a right angle.

A single qualifying rectangle is sufficient to retain the whole page. Slanted rectangles can qualify. Isolated or disconnected line fragments do not become tables merely because their bounding box is rectangular.

## Relationship to extraction

The fast pipeline uses `has_table` to avoid OCR on rejected pages. The debug pipeline writes the selected pages, then applies OCR and table export to that reduced PDF. Consequently pipeline `page` values refer to retained-page order, not original-page indices.

Detection and extraction use different cell checks. A slanted frame or decorative border can pass detection while producing no exportable table, or an unwanted single-cell table. `hasTables` from detection/debug therefore reports page selection, whereas `hasTables` from `process_pdf`/`tables_to_json` reports whether their final array is nonempty.

## Limitations and errors

Borderless tables, tiny cells, pale rules, large gaps, and perspective distortion are not handled reliably. A page border can be a false positive. This is not a classifier trained on table content.

Selected pages are rewritten as raster PDFs, without labels. Their original text layers, vector objects, and interactive structure are not preserved as such; physical dimensions follow rounding at 300 DPI. Use OCR afterward if text extraction is needed.

Unreadable/invalid/locked PDFs, rendering failures, output conflicts, and write failures are errors; finding no rectangles is not. The source remains unchanged.

## Tests

[`tests/integration/test_detect_tables_pdf.cpp`](../tests/integration/test_detect_tables_pdf.cpp) generates blank pages, rectangles, grids, skewed and broken shapes, disconnected lines, and multipage PDFs. It checks selection/order, no-output behavior, and output/path validation without requiring an external document.

```sh
ctest --test-dir build -R '^detect_tables_pdf$' --output-on-failure
```
