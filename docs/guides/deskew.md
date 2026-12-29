# Straighten a page or inspect its lines

**English** · [Русский](../ru/guides/deskew.md)

[Start here](../getting-started/quickstart.md) · [Architecture](../development/architecture.md) · [CLI reference](../reference/cli.md)

A slightly tilted scan and a sideways table need different corrections. Use `pdf_deskew` for a tilted page. For a table turned by 90°, 180° or 270°, use `pdf_extract_tables` in the default `auto` mode. A single page can contain tables facing different directions.

```sh
pdf_highlight_lines input.pdf
pdf_deskew input.pdf
```

Both commands read the original. Do not feed the red overlay into extraction. Both outputs are raster PDFs, even on pages that needed no correction.

## Red-line diagnostics

Open `output/red_lines/input.pdf`. Red marks long lines, not every cell border. A short divider may be absent here and still appear in file 06 of the [fast trace](../reference/debug-report.md#trace-files). Highlighting and deskew look for lines spanning at least 10% of the page along their main axis. Cell detection also uses shorter lines, down to 2%.

## Skew estimation

Open `output/rotated_docs/input.pdf` and check the outer corners. The canvas expands and new margins are white. If too few straight lines qualify, the angle stays unchanged. Long decorative edges can outweigh the table. The tool cannot flatten a curved page or correct perspective.

[How the extractor handles tilt](../development/algorithms.md#deskew-and-orientation)
