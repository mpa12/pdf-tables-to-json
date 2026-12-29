# Read the JSON output

**English** · [Русский](../ru/reference/json-output.md)

[Start here](../getting-started/quickstart.md) · [OCR](../guides/text-layer.md) · [Architecture](../development/architecture.md)

These rules apply to the array from `pdf_extract_tables`, the files written by `pdf_extract_tables_debug` and `pdf_extract_tables_from_text_layer`, and the `data` array returned for these operations by the [JSON protocol](json-protocol.md#response). See [two complete PDF and JSON pairs](../examples/README.md).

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

### Empty cells and line breaks

This [synthetic example](../development/experiments/office.md#office-style-baseline) shows a heading across three columns, a blank and a two-line cell:

![Heading over a code, an amount and an empty cell, followed by a two-line city name and two amounts](../assets/office-table.png)

```json
[
  {"page": 2, "table": [
    ["Цена"],
    ["0012", "-12,50", ""],
    ["Москва\nРоссия", "1 234,56", "789"]
  ]}
]
```

This is one table from the sample. The heading appears once. The empty cell is `""`, and the line break stays inside the first cell of the last row.

## Page numbering

- **Fast extraction and debug:** `page` counts pages the detector kept. If it keeps only pages 3 and 7, their numbers are 1 and 2. A kept page counts even when it exports nothing, so the first object can have `page: 2`.
- **Standalone text-layer export:** `page` counts pages in the PDF you supplied.

For example, the [office sample](../development/experiments/office.md#office-style-baseline) starts with a cover page, then two tables on page 2 and one on each remaining page. The same PDF gives these `page` values:

| Command | Values in output order |
|---|---|
| `pdf_extract_tables ruled.pdf` | `1, 1, 2, 3, 4` |
| `pdf_extract_tables_from_text_layer ruled.pdf` | `2, 2, 3, 4, 5` |

Use `sourcePage` and `retainedPage` in the [debug report](debug-report.md#debug-report) to recover original page numbers for a fast run.

## Logical cell ranges

A merged cell appears once, in its first row. There are no placeholders for the positions it spans. The array has no coordinates, `rowspan` or `colspan`. For example:

```json
[{"page": 1, "table": [["Total"], ["A", "001"], ["002"]]}]
```

If `A` spans two rows, `002` is in the second physical column even though it is the first value in its row. Padding every row on the right would put it in the wrong column. Use the report's `exportIndex` and `exportPosition` to match physical cells to values. [Worked example](debug-report.md#debug-report).

## Export an existing text layer

`pdf_extract_tables_from_text_layer` finds cells by their borders and reads their contents from an **existing PDF text layer**. It does not run OCR. For scans, use `pdf_extract_tables` or add a text layer first.

For a searchable PDF in the current directory:

```sh
pdf_extract_tables_from_text_layer input.pdf
```

Use a relative input path. The command prints progress to stdout and saves the array in `output/json_docs/input.json`. It creates missing directories but never overwrites a file. [Protocol mode](json-protocol.md) returns the array as `data` and includes the path to the JSON file.

This command does not apply the fast selector, deskew or automatic orientation checks. To disable OCR while keeping the fast grid selection, use `pdf_extract_tables input.pdf --text-mode native` instead. For in-memory extraction, see [C++ integration](../integration/cpp.md#images-in-memory).
