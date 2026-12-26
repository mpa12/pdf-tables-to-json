# Table reconstruction and JSON export

[Start here](0_start_here.md) · [OCR](8_pdf_add_text_layer.md) · [Architecture](2_architecture.md)

`pdf_extract_tables_from_text_layer` finds cells by their borders and reads their contents from an **existing PDF text layer**. It does not run OCR. For scans, use `pdf_extract_tables` or add a text layer first.

## Usage and API

With the [Compose service](10_contributing.md#development-environment) running and a searchable `documents/input.pdf`:

```sh
docker compose exec -T pdf-tools pdf_extract_tables_from_text_layer documents/input.pdf
```

Use a relative input path. The command prints progress to stdout and saves the array in `output/json_docs/input.json`. It creates missing directories but never overwrites a file. [Protocol mode](3_cli_json_protocol.md) returns the array as `data` and includes the path to the JSON file.

Header: [`src/tables/pdf_extract_tables_from_text_layer.h`](../src/tables/pdf_extract_tables_from_text_layer.h).

- `parsing::tables_to_json::process_pdf(input)` writes a JSON file.
- `extract_tables(words, image, dpi = 300, stats = nullptr)` returns `vector<Table>` without PDF I/O or diagnostic output. Optional `ExtractionStats` receives the number of omitted words. Word boxes must be in PDF points in the image's top-left coordinate system, at the same DPI used for geometry conversion.
- `extract_page(page, stats = nullptr, has_text = nullptr)` optionally reports extraction statistics and whether usable text was found. The standalone processing wrapper emits warnings; extraction callers choose their own diagnostic policy.
- `Table` is `vector<vector<string>>`; `Word` stores `left`, `top`, `right`, `bottom`, and UTF-8 `text`.

## Output contract

The document result is an array of objects. Each object has:

| Field | Type | Meaning |
|---|---|---|
| `page` | integer | 1-based page number in the PDF being exported |
| `table` | array of row arrays | Detected cells in reading order |
| each cell | string | Text within that cell; `""` when empty |

A page can contain several tables. The tool lists them from top to bottom. If two start at the same height, the left one comes first. A table that continues on another page becomes a separate object.

No tables gives `[]`. A grid without readable text gives empty strings in its cells.

Within each cell, spaces separate words and newlines separate lines. A thin minus just left of a digit string can share its line when their centers are close relative to the digit height. If OCR returns the sign and digits as separate words, the space stays in the output. JSON escapes control characters. Values such as `0012` stay strings with their leading zeros. The tool does not correct OCR mistakes.

A merged cell appears once, in its first row. The output has no placeholders, coordinates, `rowspan` or `colspan`. Rows can have different lengths, so the same index may refer to different columns.

**Which page does `page` refer to?** `pdf_extract_tables_from_text_layer` counts pages in the PDF you give it. Legacy debug mode removes unselected pages before export. Fast mode counts its own retained pages, including any that export no tables. It can select different pages from legacy debug mode. For example, if the detector keeps only pages 3 and 7, they become pages 1 and 2. The result array does not include their original numbers. For fast extraction, use the [debug report](1_build_and_usage.md#debug-report) to map retained pages back to source pages and ragged values back to physical cells.

## Fast grid selection

The [fast selector](../src/pipeline/grid_selection.cpp) works on a single grayscale render. It tries a fixed cutoff of 180 first. Evidence of [faint rules or uneven paper](4_pdf_enhance_contrast.md#fast-pipeline) can trigger a second candidate using the local mean minus 14. This is a geometry decision, separate from local text preparation and OCR retries.

1. Denoise and align each candidate independently. Detect rules and check the rasterized mask for a qualifying rectangle. If it passes, keep the candidate even if reconstruction later finds no cells.
2. If the check fails, try repair only with at most 512 segments, at least five axis-aligned segments and at least two on each axis. The repaired mask must pass the rectangle check and have a group of at least two cells sharing an enclosing contour.
3. Compare the **largest group**, not total cells. An adaptive group of zero or one never wins. A larger adaptive group of at least two wins. In a multi-cell tie, adaptive wins only if it alone has a [strong component](7_pdf_filter_table_pages.md#structural-evidence-in-the-fast-pipeline). Otherwise keep the fixed result, which may be rejection.

A retained candidate supplies the image, optional transform, repaired mask and indexed grid. Fast mode reads native words only if it found cells, maps them into this frame and calls `assign_words`. It [checks ink and runs cell OCR](8_pdf_add_text_layer.md#fast-cell-preparation) as needed. [Column profiles](8_pdf_add_text_layer.md#logical-column-profiles) can request retries, never substitute values. The worker assigns the OCR words to the same grid and calls `export_grid` directly. It does not call `extract_page` or repeat detection.

## Reconstruction algorithm

Standalone `extract_page` renders at 300 DPI, collects Poppler words and calls `extract_tables`. It does not run the fast selector, deskew, check native ink, clean borders for OCR or retry readings. It processes each input page, including frames that a page filter might reject. The fast path shares the reconstruction and export steps below, not the standalone PDF reader.

1. For a PDF, `page_words` drops blank text and nonfinite or nonpositive boxes. For an image, supply words already in its coordinate frame.
2. Detect rule geometry with the shared 2% minimum-projection policy and rasterize it into a mask.
3. Repair narrowly constrained geometry defects before finding cells:
   - [Repair short gaps and junctions](#local-rule-repair) in the geometry mask. Do not close the whole mask or modify the source image.
   - Remove a thin crossing scratch only when neighboring thicker rules and dangling ends provide geometric evidence that it is not a real column divider.
4. Identify closed interior regions, requiring minimum dimensions and at least 85% occupancy of their bounding rectangle. Smooth narrow border notches in the already-enclosed region silhouette, within the 2-point geometry tolerance. Wide cutouts and nonrectangular spans remain invalid.
5. Require a convex, approximately axis-aligned four-corner outline. If coarse contour simplification displaces a corner, retry with finer precision rather than relaxing alignment.
6. Group cells sharing an enclosing contour. Convert boundary centers to PDF points and [index each group separately](#logical-cell-ranges).
7. Assign each word once to the cell with greatest positive intersection area. An equal overlap keeps the first match. Words outside all cells are omitted. Only the standalone wrapper prints the warning.
8. Group cells by their top boundary, sort each row left-to-right, and format each cell's words into lines.

### Logical cell ranges

`reconstruct_grid` calls `index_cells` for each enclosing contour. `GridCell::range` stores the zero-based `row` and `column` and the positive `rowspan` and `colspan`. The covered columns are `[column, column + colspan)`, not the positions of strings in a JSON row. For example, a header above three unequal columns spans three columns even if it is empty. A divider must appear in at least one confirmed cell boundary to count. The algorithm does not infer hidden dividers from text.

For each axis, neighboring contour boxes can overlap slightly at tilted or thick rules. The logical end may move to the neighboring start if the sides share more than 2 points on the other axis, the overlap is at most 4 points (two edge tolerances) and it covers less than half of either cell on that axis. Physical boxes never move.

Sorted sides can follow gradual drift in steps of at most 2 PDF points. A cluster stops before the opposite side of any cell that starts in it. This preserves narrow cells that passed contour validation. Each side keeps its cluster index. Export still uses `grid_edges` with its original 2-point limit from the first coordinate in each cluster.

A row sweep checks for overlapping column intervals without allocating a dense matrix. Cells ending at a row boundary leave before new cells enter. Gaps are allowed. Nonfinite coordinates, nonpositive dimensions or overlapping logical ranges leave the whole group's `range` unset. Other groups are independent. Word assignment and JSON export still use the original geometry and ordering, even for an inconsistent group.

`bounds` stores the physical border centers in PDF points. `interior` is the original contour rectangle in page pixels. In the fast pipeline, `ocr_bounds` records the source pixels used by the selected OCR attempt, before any retry padding or scaling. This is not a guarantee that the reading survived the pale confidence check. It stays empty when OCR is skipped, including cells read from native text. None of these fields are serialized.

### Local rule repair

[Rule repair](../src/tables/rule_repair.cpp) works in both directions after deskewing. It accepts only axis-aligned segments. The shared line detector and rasterizer do not join gaps.

- At a T junction, short ink islands can support an extension up to 6 PDF points. No continuous blank run may exceed half a point and the total missing length may not exceed 2 points. The perpendicular rule must continue on both sides.
- For a blank break between two fragments, require open tips, similar widths (at most a factor of two), matching centerlines within half the thinner stroke or one pixel, and perpendicular edges connected by an existing opposite side. The gap must fit within both 2 points and one eighth of the measured span. A missing crossing can be repaired in both directions.
- A blank T ending needs a divider that already crosses two separated rules. A broken corner needs two tips near the same intersection and a surviving path around the other three sides. A full missing divider has no pair of tips to join.

Cell detection uses geometry, not word content. It cannot infer a table from spaces or fill in missing columns from values. It can repair some gaps in the grid, but not every damaged border.

## Borderless tables (test-only experiment)

[`experimental::borderless`](../src/tables/borderless.h) is built only with tests. No installed command calls it. It takes `page_words(page)` and a ruled `Grid` populated by `assign_words` in the same PDF point frame. It returns a combined grid for `export_grid`. Pass an empty grid to measure text geometry alone. The function neither renders the page nor runs OCR.

1. `make_lines` groups words by center and height. Require a common vertical overlap of 35% of the line height. Split fields at gaps of at least one line height.
2. Group consecutive lines with the same field count, similar height and regular pitch. Require at least two columns and three data rows, excluding an optional all-text header. A clear strip at least 60% of the first line height must separate each pair of columns across all rows.
3. Each column must repeat a left, right, center or decimal position within 45% of a line height. Decimal positions are estimates from ASCII word widths, not glyph coordinates. `ColumnProfile` checks data types without changing values. A leading index, trailing integer or trailing identifier alone does not count as evidence. Reject unknown or mixed types, long fields and dotted leaders.
4. Place virtual edges halfway through the shared gaps. Keep the original words, leave pixel interiors empty and use `index_cells` for logical ranges. An overlapping ruled group takes priority unless it matches exactly the interior rows and columns of the candidate by logical position and word boxes. In that case replace the fragment instead of exporting it twice.

### Measurement and limits

Run `docker run --rm --network none pdf-tools:dev-build ctest --test-dir /build -R '^borderless' -V` with the [Docker build image](10_contributing.md#build-and-test). The [corpus test](../tests/e2e/test_borderless_corpus.cpp) generates 18 single-page PDFs with Cairo and uses Poppler, the text-only detector and the standard JSON writer. Only an exact match of the page and all cell strings counts as a true positive. A wrong table counts as an extra prediction and leaves the reference unmatched.

On these fixtures: **7 TP, 0 FP, 2 FN** (precision 7/7, recall 7/9). Five positives reuse one layout with different rules or scales. The nine negatives cover prose, lists, parallel columns, contents with and without leaders, headings, captions, isolated numbers and a blank page. The [integration test](../tests/integration/test_borderless_pdf.cpp) separately checks the combined grid for all five rule variants and a complete ruled table.

The missed examples are an all-text table and a table with two data rows. Empty or wrapped cells, close columns, irregular spacing and adjacent text with the same field count can also break detection. Repeated numeric lists or aligned dates can resemble tables. This small synthetic suite is not an estimate of accuracy on real documents.

### Possible integration (not enabled)

Start with a default-off library option. Reuse native words already read under the document lock. Before discarding a page with no ruled table, try the detector only if the text layer is usable and the coordinate frame is unchanged. Skip ruled pages initially to avoid extra work. Keep virtual cells out of OCR and pass accepted groups to the existing ordered export and retained-page numbering. Mixed pages and partial grids need separate validation before enabling the combined path.

## Limitations and diagnostics

- **Missing tables:** Check for missing, pale, dashed, or short borders. Large gaps, skew, and perspective distortion can also prevent the tool from finding cells.
- **Extra or combined tables:** A decorative rectangle can look like a single cell. Nearby or shared borders can join separate tables.
- **Misplaced words:** The tool assigns each word to the cell with the greatest overlap. It never splits a word across cells. Check OCR bounding boxes if words appear in the wrong cell. The tool assumes horizontal, left-to-right text.

If the PDF has no usable text, the tool warns you and leaves cells empty. If a page has no cells to export, it warns you and skips the page. Neither case is an error. Use standalone or legacy debug mode to see warnings. Fast mode hides them.

Invalid/locked PDFs, invalid paths, output conflicts, and rendering/writing failures are errors. File output is published without overwrite after complete serialization; the source is unchanged.

## Tests

[`tests/unit/test_table_extraction.cpp`](../tests/unit/test_table_extraction.cpp) and [`tests/integration/test_pdf_extract_tables_from_text_layer.cpp`](../tests/integration/test_pdf_extract_tables_from_text_layer.cpp) exercise synthetic line masks and generated PDFs: multiline/empty cells, spans, closely spaced rows, adjacent tables, open borders, restricted geometry repairs, UTF-8/JSON serialization, page numbering, and output safety. These tests do not depend on bundled PDF content.

```sh
docker run --rm --network none pdf-tools:dev-build ctest --test-dir /build -R '^pdf_extract_tables_from_text_layer\.' --output-on-failure
```

Additional optional real-document regression tests are described in the [build guide](1_build_and_usage.md); their fixture-specific assertions are not part of this API contract.
