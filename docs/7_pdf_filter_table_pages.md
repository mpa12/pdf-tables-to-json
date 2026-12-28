# Keep pages that look like tables

[Start here](0_start_here.md) · [Build guide](1_build_and_usage.md) · [Table export](9_pdf_extract_tables_from_text_layer.md)

Use this command if you need a shorter **PDF**, not a JSON array. For JSON, pass the original directly to `pdf_extract_tables`. The filter turns pages into images and discards selectable text.

```sh
pdf_filter_table_pages input.pdf
```

Use a relative input path. The command saves matching pages in their original order to `output/detect_tables_docs/input.pdf`. It takes no other positional arguments and never overwrites the output.

If no pages match, the command succeeds without saving a PDF. The output directory may still exist. [Protocol mode](3_cli_json_protocol.md) returns `status: "ok"`, `hasTables: false` and an empty artifacts object. It creates no file at the requested destination.

## Why a page can pass but produce no table

The filter looks for a closed, roughly rectangular region. A decorative frame around a certificate can qualify. A table with a broken outer edge may not. The tool keeps the entire page, not just the rectangle, and never reads the words to decide.

Fast extraction can [repair short gaps](9_pdf_extract_tables_from_text_layer.md#local-rule-repair) before giving up. It can therefore recover pages the standalone filter misses. Conversely, a tilted frame can pass page selection without producing any exportable cells. The [protocol](3_cli_json_protocol.md#response) reports selected pages for detection and legacy debug, but exported tables for extraction.

## Structural evidence in the fast pipeline

In the [debug trace](debugging.md), file 08 labels groups of connected borders:

- **Strong:** cells share edges, lines join and align, and most of the structure has visible ink and borders cells.
- **Ambiguous:** some cells close, but the evidence is weaker. A lone box often lands here.
- **Unlikely:** no enclosed cells, or an outline that follows all four page margins.

These labels help [choose between grids](9_pdf_extract_tables_from_text_layer.md#fast-grid-selection) of equal size. They do not veto a page. Even a stamp can look strong. See the [false positives](experiments/grid.md#page-selection-and-structural-evidence), [measurement fields](measurement.md#structural-evidence) and [C++ interface](../src/tables/pdf_filter_table_pages.h).
