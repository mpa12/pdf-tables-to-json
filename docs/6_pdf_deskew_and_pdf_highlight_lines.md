# Straighten a page or inspect its lines

[Start here](0_start_here.md) · [Architecture](2_architecture.md) · [Build guide](1_build_and_usage.md)

A slightly tilted scan and a sideways table need different corrections. Use `pdf_deskew` for a tilted page. For a table turned by 90°, 180° or 270°, use `pdf_extract_tables` in the default `auto` mode. A single page can contain tables facing different directions.

```sh
pdf_highlight_lines input.pdf
pdf_deskew input.pdf
```

Both commands read the original. Do not feed the red overlay into extraction. Both outputs are raster PDFs, even on pages that needed no correction.

## Red-line diagnostics

Open `output/red_lines/input.pdf`. Red marks long lines, not every cell border. A short divider may be absent here and still appear in file 06 of the [fast trace](debugging.md#trace-files). Highlighting and deskew look for lines spanning at least 10% of the page along their main axis. Cell detection also uses shorter lines, down to 2%.

## Skew estimation

Open `output/rotated_docs/input.pdf` and check the outer corners. The canvas expands and new margins are white. If too few straight lines qualify, the angle stays unchanged. Long decorative edges can outweigh the table. The tool cannot flatten a curved page or correct perspective.

## Fast pipeline

Standalone deskew estimates one angle from the more numerous set of long horizontal or vertical lines. Fast extraction looks for lines that agree with the grid. A tilted table can outweigh decorative marks, but two equally prominent grids at different angles may prevent correction. Check the applied angle in file 05.

A small tilt correction moves both the pixels and the PDF word boxes. A separate [orientation decision](decisions/003-table-orientation.md) can then change the reading order of an individual table. See the [deskew](../src/pdf/pdf_deskew.h) and [line detection](../src/image/line_detection.h) interfaces.
