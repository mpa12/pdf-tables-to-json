# Table reconstruction and JSON export

[Start here](0_start_here.md) · [OCR](8_ocr_and_text_layers.md) · [Architecture](2_architecture.md)

`tables_to_json` combines visible ruled-cell geometry with an **existing PDF text layer**. It does not perform OCR. For a scan, use `process_pdf` end to end, or create a text layer first.

## Usage and API

```sh
./build/bin/tables_to_json input.pdf
```

Output is `output/json_docs/input.json`. The input path is relative, output directories are created as needed, and existing JSON is not overwritten. Progress is printed to stdout; the array is stored in the output file. [Protocol mode](3_cli_json_protocol.md) returns the array as `data` and reports the JSON artifact path.

Header: [`src/tables/tables_to_json.h`](../src/tables/tables_to_json.h).

- `parsing::tables_to_json::process_pdf(input)` writes a JSON file.
- `extract_page(poppler::page&)` renders the page and obtains text boxes from Poppler.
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

Multiple tables can share a page number. Tables are ordered top-to-bottom, then left-to-right for equal top coordinates. A continuation on another page is a separate object. No detected tables produces `[]`; a detected grid with no usable text produces empty strings, not OCR output.

Within a cell, words are ordered into visual lines, joined with spaces, and lines are separated by newline characters. JSON escapes control characters. Numeric-looking strings remain strings, including leading zeros. There is no numeric parsing or OCR correction.

Only actual detected cells are emitted. A merged cell occurs once, in the row where it starts. There are no placeholder cells for its span, no coordinates, and no `rowspan`/`colspan` fields. Row lengths may differ; array indices are not necessarily globally aligned column indices.

**Pipeline numbering differs from original-document numbering.** The standalone command numbers the pages of its input PDF. Debug mode exports a PDF from which unselected pages have already been removed. Fast mode deliberately matches that retained-page numbering. If original-page provenance is required, the current result schema does not provide it.

## Reconstruction algorithm

1. Render at 300 DPI and collect usable Poppler text boxes, or receive image/words directly from the fast OCR path.
2. Detect rule geometry with the shared 2% minimum-projection policy and rasterize it into a mask.
3. Repair narrowly constrained geometry defects before finding cells:
   - Extend an axis-aligned rule tail toward an existing perpendicular rule only when source ink supports it, allowing bounded sub-point gaps. This is not global border closing.
   - Remove a thin crossing scratch only when neighboring thicker rules and dangling ends provide geometric evidence that it is not a real column divider.
4. Identify closed interior regions, requiring minimum dimensions and at least 85% occupancy of their bounding rectangle. Smooth narrow border notches in the already-enclosed region silhouette, within the 2-point geometry tolerance. Wide cutouts and nonrectangular spans remain invalid.
5. Require a convex, approximately axis-aligned four-corner outline. If coarse contour simplification displaces a corner, retry with finer precision rather than relaxing alignment.
6. Group cells sharing an enclosing contour. Convert boundary centers to PDF points and merge nearby coordinates within 2 points.
7. Assign each word once to the cell with greatest positive intersection area. Words outside all cells are omitted with a warning.
8. Group cells by their top boundary, sort each row left-to-right, and format each cell's words into lines.

Text is used only after geometry establishes cells. There is **no whitespace-based table fallback** and no reconstruction of missing columns from values. The mask repairs are specific geometric heuristics, not a general solution to damaged grids.

## Limitations and diagnostics

Borderless tables, pale/dashed/short rules, major gaps, substantial skew, and perspective distortion may be missed. Nearby or shared borders can merge tables. Decorative rectangles can become single-cell tables. Words crossing a boundary are assigned whole, not split, and inaccurate OCR boxes can select the wrong cell. Reading order assumes horizontal left-to-right text.

A PDF without usable text produces a warning and empty cells. A page without exportable cells produces a warning and is omitted. These are successful extraction outcomes, not exceptions. The fast CLI suppresses these warnings; use standalone/debug processing for diagnosis.

Invalid/locked PDFs, invalid paths, output conflicts, and rendering/writing failures are errors. File output is published without overwrite after complete serialization; the source is unchanged.

## Tests

[`tests/unit/test_table_extraction.cpp`](../tests/unit/test_table_extraction.cpp) and [`tests/integration/test_tables_to_json.cpp`](../tests/integration/test_tables_to_json.cpp) exercise synthetic line masks and generated PDFs: multiline/empty cells, spans, closely spaced rows, adjacent tables, open borders, restricted geometry repairs, UTF-8/JSON serialization, page numbering, and output safety. These tests do not depend on bundled PDF content.

```sh
ctest --test-dir build -R '^tables_to_json$' --output-on-failure
```

Additional optional real-document regression tests are described in the [build guide](1_build_and_usage.md); their fixture-specific assertions are not part of this API contract.
