# Frequently asked questions

**English** · [Русский](ru/faq.md)

[Documentation](README.md) · [Examples](examples/README.md) · [Visual debugging](guides/visual-debugging.md)

## Why did I get `[]`?

Check the exit code first. With code `0`, `[]` means no table was exported. Check whether the cells have visible borders. Spaces, shading or underlined totals alone do not form a grid. On a scan, check for broken or faint lines in the [line and cell views](guides/visual-debugging.md). A page can pass the initial filter without yielding any usable cells.

## Why are the cells empty?

If you see rows of `""`, the extractor found the grid. Try `pdf_extract_tables input.pdf` without `--text-mode native`. Native mode can read selectable words but cannot read pixels. The standalone text-layer exporter also skips OCR. [Compare the two modes on a scan](examples/README.md#scanned-balance-sheet).

## Why is a number wrong?

Compare the PDF with the text you can select. A hidden text layer can differ from the printed amount. In the [debug trace](guides/visual-debugging.md), check whether the cell came from PDF words or OCR. Look for lost minus signs, decimal points and digits touching borders. Check critical values against the original, even when OCR confidence is high.

## Why are the rows different lengths?

A merged heading appears once. An empty cell still takes a position as `""`. Padding shorter rows can shift a value into the wrong column. See [logical cell ranges](reference/json-output.md#logical-cell-ranges).

## Why does the page number differ from the PDF?

`pdf_extract_tables` counts retained pages from 1, not printed page labels or all source pages. Several objects can have the same `page`. [Match the result to the original page](reference/json-output.md#page-numbering) with the debug report.

## Do I need to preprocess a scan?

Start with the original. The extractor already checks borders and can use OCR. Standalone image tools create new raster PDFs and discard selectable text. Use them to inspect a problem, not as mandatory first steps.

## Why can't I run the same command twice?

File-producing tools refuse to overwrite earlier results. Start in a fresh directory with a relative input path. Protocol requests also need a new workspace for every run. Direct extraction writes to stdout instead: shell redirection with `>` **can** overwrite a file.
