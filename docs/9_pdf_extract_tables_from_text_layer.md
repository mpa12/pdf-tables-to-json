# Table reconstruction and JSON export

[Start here](0_start_here.md) · [OCR](8_pdf_add_text_layer.md) · [Architecture](2_architecture.md)

`pdf_extract_tables_from_text_layer` finds cells by their borders and reads their contents from an **existing PDF text layer**. It does not run OCR. For scans, use `pdf_extract_tables` or add a text layer first.

## Usage and API

```sh
./build/bin/pdf_extract_tables_from_text_layer input.pdf
```

Use a relative input path. The command prints progress to stdout and saves the array in `output/json_docs/input.json`. It creates missing directories but never overwrites a file. [Protocol mode](3_cli_json_protocol.md) returns the array as `data` and includes the path to the JSON file.

Header: [`src/tables/pdf_extract_tables_from_text_layer.h`](../src/tables/pdf_extract_tables_from_text_layer.h).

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

A page can contain several tables. The tool lists them from top to bottom. If two start at the same height, the left one comes first. A table that continues on another page becomes a separate object.

No tables gives `[]`. A grid without readable text gives empty strings in its cells.

Within each cell, spaces separate words and newlines separate lines. JSON escapes control characters. Values such as `0012` stay strings with their leading zeros. The tool does not correct OCR mistakes.

A merged cell appears once, in its first row. The output has no placeholders, coordinates, `rowspan` or `colspan`. Rows can have different lengths, so the same index may refer to different columns.

**Which page does `page` refer to?** `pdf_extract_tables_from_text_layer` counts pages in the PDF you give it. Debug mode removes unselected pages before export. Fast mode uses the same numbering. For example, if the detector keeps only pages 3 and 7, they become pages 1 and 2. The JSON does not include their original numbers.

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

The tool finds cells before it reads text. It cannot infer a table from spaces or fill in missing columns from values. It can repair some gaps in the grid, but not every damaged border.

## Limitations and diagnostics

- **Missing tables:** Check for missing, pale, dashed, or short borders. Large gaps, skew, and perspective distortion can also prevent the tool from finding cells.
- **Extra or combined tables:** A decorative rectangle can look like a single cell. Nearby or shared borders can join separate tables.
- **Misplaced words:** The tool assigns each word to the cell with the greatest overlap. It never splits a word across cells. Check OCR bounding boxes if words appear in the wrong cell. The tool assumes horizontal, left-to-right text.

If the PDF has no usable text, the tool warns you and leaves cells empty. If a page has no cells to export, it warns you and skips the page. Neither case is an error. Use standalone or debug mode to see warnings. Fast mode hides them.

Invalid/locked PDFs, invalid paths, output conflicts, and rendering/writing failures are errors. File output is published without overwrite after complete serialization; the source is unchanged.

## Tests

[`tests/unit/test_table_extraction.cpp`](../tests/unit/test_table_extraction.cpp) and [`tests/integration/test_pdf_extract_tables_from_text_layer.cpp`](../tests/integration/test_pdf_extract_tables_from_text_layer.cpp) exercise synthetic line masks and generated PDFs: multiline/empty cells, spans, closely spaced rows, adjacent tables, open borders, restricted geometry repairs, UTF-8/JSON serialization, page numbering, and output safety. These tests do not depend on bundled PDF content.

```sh
ctest --test-dir build -R '^pdf_extract_tables_from_text_layer\.' --output-on-failure
```

Additional optional real-document regression tests are described in the [build guide](1_build_and_usage.md); their fixture-specific assertions are not part of this API contract.
