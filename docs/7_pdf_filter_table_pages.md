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

`pdf_extract_tables` first checks the same line mask. If no rectangle qualifies, it tries local repair only for candidates with at most 512 segments, at least five axis-aligned segments and at least two in each direction. This bounds the extra work on noisy pages. The repaired mask must pass `has_table_mask` and yield at least two cells sharing an enclosing contour. A single recovered frame is not enough. Rejected candidates never reach OCR.

This fallback uses the existing render and detection results. It does not change `pdf_filter_table_pages` or the selection stage of `pdf_extract_tables_debug`. The debug pipeline can therefore miss a page recovered by the fast path.

Both pipelines number the pages they keep, starting at 1. If the detector keeps only source pages 3 and 7, their JSON `page` values are 1 and 2.

Detection and export use different checks. A decorative border or tilted frame can pass detection but produce no table or a single unwanted cell.

- In detection and debug mode, `hasTables` means the detector kept at least one page.
- In `pdf_extract_tables` and `pdf_extract_tables_from_text_layer`, `hasTables` means the output array contains at least one table.

## Structural evidence in the fast pipeline

The [structure analyzer](../src/tables/table_structure.cpp) reuses the deskewed axis-aligned segments and the sides of enclosed cells from the repaired mask. It snaps coordinates within the export grid tolerance (2 PDF points). It splits overlapping sides at their endpoints and uses a sweep over active horizontal spans to find vertical crossings. This avoids comparing every pair of lines. Connected components of the resulting graph are candidates. A face comes from reconstruction, not from a guessed bounding box.

- A turn with two perpendicular arms is an L, a three-arm junction is a T and a four-arm crossing is an X. One arm marks a loose end. Straight subdivisions do not count as corners.
- A shared section has two incident cell faces. Sections without a face contribute to the open fraction by length. A coordinate repeats at two or more junctions; three or more give evidence of an aligned row or column. Spacing need not be uniform.
- Support is the fraction of line length backed by source ink within the masked tolerance band. It uses the detector's dark threshold or the local contrast test for pale strokes. A repaired gap can close a face without adding ink. The nearest page margin is measured in PDF points.

A **strong** component has a shared section, a T or X, and an aligned row or column. More length must be supported than unsupported, and more must border cells than remain open. No weighted score is fitted. Other components with faces are **ambiguous**, except for outlines close to all four page edges within the grid tolerance. Those and components without faces are **unlikely**. A ruled stamp can have exactly the same geometry as a table. These labels describe evidence, not probabilities.

When the fixed and local passes tie on the largest group of two or more cells, the local pass wins only if it alone has a strong component. Otherwise the previous choice stands. No label rejects a page or removes a cell. `measure_pdf` exposes the chosen pass (`adaptive`) and its `components` in `PageMetrics` for retained pages. Ordinary extraction only builds graphs to resolve ties. Neither the output JSON nor the standalone detector includes these diagnostics.

## Limitations and errors

Borderless tables, tiny cells, pale rules, large gaps, and perspective distortion are not handled reliably. A page border can be a false positive. This is not a classifier trained on table content.

Selected pages are rewritten as raster PDFs, without labels. Their original text layers, vector objects, and interactive structure are not preserved as such; physical dimensions follow rounding at 300 DPI. Use OCR afterward if text extraction is needed.

Unreadable/invalid/locked PDFs, rendering failures, output conflicts, and write failures are errors; finding no rectangles is not. The source remains unchanged.

## Tests

[`tests/integration/test_pdf_filter_table_pages.cpp`](../tests/integration/test_pdf_filter_table_pages.cpp) generates blank pages, rectangles, grids, skewed and broken shapes, disconnected lines, and multipage PDFs. It checks selection/order, no-output behavior, and output/path validation without requiring an external document.

```sh
ctest --test-dir build -R '^pdf_filter_table_pages\.' --output-on-failure
```
