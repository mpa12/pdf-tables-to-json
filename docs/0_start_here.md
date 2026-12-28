# Extract your first table

Use `pdf-tables-to-json` when you can see lines around the cells. The PDF can contain selectable text, scanned pages or both. The installed commands do not infer columns from spaces alone.

## Run the extractor

[Install the CLI](../README.md#install-the-cli) or [use Docker](1_build_and_usage.md#docker). Replace `input.pdf` with your file:

```sh
pdf_extract_tables input.pdf
```

This prints JSON to the terminal. To save it, run `pdf_extract_tables input.pdf > tables.json` with a **new filename**. The shell clears an existing file before the command starts. Use the result only if the command exits with code `0`.

## Read the result

Here is the image on page 3 of the [sample PDF](experiments/office.md#repeat-the-run). The first page has no table, so the extractor skips it. Page 3 becomes the second page kept for export.

![Scanned table with a heading spanning three columns, an empty cell and a two-line city name](assets/office-table.png)

This is the part of the output for that page, shown as a one-item array:

```json
[
  {"page": 2, "table": [
    ["Цена"],
    ["0012", "-12,50", ""],
    ["Москва\nРоссия", "1 234,56", "789"]
  ]}
]
```

The heading appears once, not three times. The empty cell is `""`. All values are strings, so `0012` keeps its zeros and the two lines stay in one cell. [How to interpret page numbers and merged cells](9_pdf_extract_tables_from_text_layer.md#output-contract).

The same page with `pdf_extract_tables input.pdf --text-mode native` gives:

```json
[{"page": 2, "table": [[""], ["", "", ""], ["", "", ""]]}]
```

The borders are still visible, but this page has no selectable words. `native` disables optical character recognition (OCR). Leave the default `auto` mode on for scans. Check important amounts and signs against the original even when the output looks plausible.

## What to do next

| I want to… | Read |
|---|---|
| Understand `[]`, missing rows or a wrong value | [Diagnose a result](debugging.md) |
| Call the extractor from a program | [Direct CLI](1_build_and_usage.md#call-from-another-program) · [JSON protocol](3_cli_json_protocol.md) · [PHP and Laravel](https://github.com/mpa12/pdf-tables-to-json-php) · [C++](cpp.md) |
| Keep just the pages with tables | [Page filtering](7_pdf_filter_table_pages.md) |
| Make a scan searchable | [Add a text layer](8_pdf_add_text_layer.md#cli-and-file-api) |
| Inspect a pale, noisy or tilted scan | [Contrast](4_pdf_enhance_contrast.md) · [Specks](5_pdf_denoise.md) · [Tilt and lines](6_pdf_deskew_and_pdf_highlight_lines.md) |
| Change the extractor | [Architecture](2_architecture.md) · [Design decisions](decisions/README.md) · [Contributing](10_contributing.md) |
| Evaluate a change | [Quality](12_quality.md) · [Performance](13_performance.md) · [Packaging](11_packaging.md) |
