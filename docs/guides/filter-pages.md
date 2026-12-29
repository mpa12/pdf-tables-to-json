# Keep pages that look like tables

**English** · [Русский](../ru/guides/filter-pages.md)

[Start here](../getting-started/quickstart.md) · [CLI reference](../reference/cli.md) · [Table export](../reference/json-output.md)

Use this command if you need a shorter **PDF**, not a JSON array. For JSON, pass the original directly to `pdf_extract_tables`. The filter turns pages into images and discards selectable text.

```sh
pdf_filter_table_pages input.pdf
```

Use a relative input path. The command saves matching pages in their original order to `output/detect_tables_docs/input.pdf`. It takes no other positional arguments and never overwrites the output.

If no pages match, the command succeeds without saving a PDF. The output directory may still exist. [Protocol mode](../reference/json-protocol.md) returns `status: "ok"`, `hasTables: false` and an empty artifacts object. It creates no file at the requested destination.

## Why a page can pass but produce no table

The filter looks for a closed, roughly rectangular region. A decorative frame around a certificate can qualify. A table with a broken outer edge may not. The tool keeps the entire page, not just the rectangle, and never reads the words to decide.

Fast extraction can [repair short gaps](../development/algorithms.md#local-rule-repair) before giving up. It can therefore recover pages the standalone filter misses. Conversely, a tilted frame can pass page selection without producing any exportable cells. The [protocol](../reference/json-protocol.md#response) reports whether any pages were selected for detection and debug, but whether any tables were exported for extraction.

[How to read the structure labels](../development/algorithms.md#structural-evidence-in-the-fast-pipeline)
