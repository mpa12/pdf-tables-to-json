# Read the JSON output

[Start here](0_start_here.md) · [OCR](8_pdf_add_text_layer.md) · [Architecture](2_architecture.md)

The [first example](0_start_here.md#read-the-result) shows a scan and its JSON side by side. These rules apply to the table array from `pdf_extract_tables`, the file written by `pdf_extract_tables_from_text_layer`, and the `data` array returned for these operations by the [JSON protocol](3_cli_json_protocol.md#response).

## Output contract

The document result is an array of objects. Each object has:

| Field | Type | Meaning |
|---|---|---|
| `page` | integer | Page number starting at 1; see [page numbering](#page-numbering) |
| `table` | array of row arrays | Detected cells in reading order |
| each cell | string | Text within that cell; `""` when empty |

A page can contain several tables. The tool lists them from top to bottom. If two start at the same height, the left one comes first. A table that continues on another page becomes a separate object.

No tables gives `[]`. A grid without readable text gives empty strings in its cells.

Spaces separate words and `\n` separates lines in a cell. If OCR reads a minus sign and the digits as two words, a space can remain between them. Preserve the strings until you know which columns contain amounts, codes or dates.

## Page numbering

- **Fast extraction:** `page` counts pages the detector kept. If it keeps only pages 3 and 7, their numbers are 1 and 2. A kept page counts even when it exports nothing, so the first object can have `page: 2`.
- **Standalone text-layer export:** `page` counts pages in the PDF you supplied. The legacy debug pipeline filters that PDF before export, so its numbers refer to the filtered file.

For example, the [office sample](experiments/office.md#office-style-baseline) starts with a cover page, then two tables on page 2 and one on each remaining page. The same PDF gives these `page` values:

| Command | Values in output order |
|---|---|
| `pdf_extract_tables ruled.pdf` | `1, 1, 2, 3, 4` |
| `pdf_extract_tables_from_text_layer ruled.pdf` | `2, 2, 3, 4, 5` |

Use `sourcePage` and `retainedPage` in the [debug report](debugging.md#debug-report) to recover original page numbers for a fast run.

## Logical cell ranges

A merged cell appears once, in its first row. There are no placeholders for the positions it spans. The array has no coordinates, `rowspan` or `colspan`. For example:

```json
[{"page": 1, "table": [["Total"], ["A", "001"], ["002"]]}]
```

If `A` spans two rows, `002` is in the second physical column even though it is the first value in its row. Padding every row on the right would put it in the wrong column. Use the report's `exportIndex` and `exportPosition` to match physical cells to values. [Worked example](debugging.md#debug-report).

## Fast grid selection

A fixed brightness cutoff works well on clean white pages. When paper is uneven or lines are faint, the extractor may also try a local cutoff. It compares the largest connected group of cells in each candidate, not the total number of rectangles on the page. A larger local group must have at least two cells to win. [Structural evidence](7_pdf_filter_table_pages.md#structural-evidence-in-the-fast-pipeline) can break a tie.

On clean grids, a light check can skip denoising and deskew. If the check fails, full selection starts again from the original grayscale render. The light path changes the cost of finding the grid, not the choice of text source. See [the comparison](experiments/performance.md#light-grid-comparison).

### Local rule repair

A gap can mean a damaged divider or an intentional merged heading. Closing every gap would split some headings and join nearby tables. The extractor repairs short breaks only where surviving strokes and junctions support a continuation. Compare 06 and 07 in the [trace](debugging.md#trace-files). See the [damaged grid tests](experiments/grid.md#damaged-rule-checks).

After repair, enclosed rectangles sharing an outline form a table. Each word goes to the cell with the greatest positive overlap. A tie keeps the first match. The exporter never splits a word across cells and drops outside text.

## Export an existing text layer

`pdf_extract_tables_from_text_layer` finds cells by their borders and reads their contents from an **existing PDF text layer**. It does not run OCR. For scans, use `pdf_extract_tables` or add a text layer first.

With the [Compose service](10_contributing.md#development-environment) running and a searchable `documents/input.pdf`:

```sh
docker compose exec -T pdf-tools pdf_extract_tables_from_text_layer documents/input.pdf
```

Use a relative input path. The command prints progress to stdout and saves the array in `output/json_docs/input.json`. It creates missing directories but never overwrites a file. [Protocol mode](3_cli_json_protocol.md) returns the array as `data` and includes the path to the JSON file.

This command does not apply the fast selector, deskew or automatic orientation checks. To disable OCR while keeping the fast grid selection, use `pdf_extract_tables input.pdf --text-mode native` instead. For in-memory extraction, see [C++ integration](cpp.md#images-in-memory).

## Borderless tables (C++ opt-in)

The fast C++ library can look for a table in aligned PDF words after the ruled selector rejects a page. This is **off by default**. The positional commands, JSON protocol, standalone exporter and legacy pipeline have no switch for it.

```cpp
#include "pipeline/pdf_extract_tables.h"

namespace fast = parsing::process_pdf;
auto pages = fast::process_pdf("input.pdf", 2, fast::TextMode::automatic,
                               fast::Borderless::enabled);
```

`measure_pdf` and `parsing::debug::trace_pdf` take the same final argument. Use `Borderless::disabled` or omit the argument for the usual behavior. Both text modes use **only original PDF words** in virtual cells. The option never enables OCR for a scan without a ruled grid.

- A retained ruled page wins, even if it contains only a fragment or exports no cells. The fallback does not look for a second table beside it. It skips deskewed pages, rotated PDF pages, crop boxes with an offset and pages whose rendered dimensions differ from the expected dimensions by more than one pixel.
- An eligible rejected page costs one extra PDF word read under the document lock, **not another render**. This includes pages that turn out to have no words or no table. The [word check](measurement.md#pdf-word-evidence) must return `potentially_usable`. It cannot prove that the text is visible, correct or complete. No border removal, ink check, retry or OCR runs on virtual cells.

See [the borderless measurements and vector prototype](experiments/alternatives.md) for known misses and the limits of these approaches.
