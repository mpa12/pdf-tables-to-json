# Grid selection and cell recognition

**English** · [Русский](../ru/development/algorithms.md)

[Architecture](architecture.md) · [Debug report](../reference/debug-report.md) · [Design decisions](decisions/README.md)

## Brightness thresholds

The [contrast command](../guides/contrast.md) uses one threshold for the whole page. Fast extraction can also compare each area with nearby paper. This helps on uneven scans, but a local cutoff can also turn shadows into lines. The extractor compares the [resulting grids](#fast-grid-selection) rather than assuming the darker image is better.

See the [comparison on synthetic pages](experiments/grid.md#binarization-checks), [C++ header](../../src/pdf/pdf_enhance_contrast.h) and [protocol option](../reference/json-protocol.md#request) `threshold`.

## Deskew and orientation

Standalone deskew estimates one angle from the more numerous set of long horizontal or vertical lines. Fast extraction looks for lines that agree with the grid. A tilted table can outweigh decorative marks, but two equally prominent grids at different angles may prevent correction. Check the applied angle in file 05.

A small tilt correction moves both the pixels and the PDF word boxes. A separate [orientation decision](decisions/003-table-orientation.md) can then change the reading order of an individual table. See the [deskew](../../src/pdf/pdf_deskew.h) and [line detection](../../src/image/line_detection.h) interfaces.

## Structural evidence in the fast pipeline

In the [debug trace](../guides/visual-debugging.md), file 08 labels groups of connected borders:

- **Strong:** cells share edges, lines join and align, and most of the detected lines follow visible ink and form cell borders.
- **Ambiguous:** some cells close, but the evidence is weaker. A lone box often lands here.
- **Unlikely:** no enclosed cells, or an outline that follows all four page margins.

These labels help [choose between grids](#fast-grid-selection) of equal size. They do not veto a page. Even a stamp can look strong. See the [false positives](experiments/grid.md#page-selection-and-structural-evidence), [measurement fields](measurement.md#structural-evidence) and [C++ interface](../../src/tables/pdf_filter_table_pages.h).

## Fast grid selection

A fixed brightness cutoff works well on clean white pages. When paper is uneven or lines are faint, the extractor may also try a local cutoff. It compares the largest connected group of cells in each candidate, not the total number of rectangles on the page. A larger local group must have at least two cells to win. [Structural evidence](#structural-evidence-in-the-fast-pipeline) can break a tie.

On clean grids, a light check can skip denoising and deskew. If the check fails, full selection starts again from the original grayscale render. The light path changes the cost of finding the grid, not the choice of text source. See [the comparison](experiments/performance.md#light-grid-comparison).

### Local rule repair

A gap can mean a damaged divider or an intentional merged heading. Closing every gap would split some headings and join nearby tables. The extractor repairs short breaks only where surviving strokes and junctions support a continuation. Compare 06 and 07 in the [trace](../reference/debug-report.md#trace-files). See the [damaged grid tests](experiments/grid.md#damaged-rule-checks).

After repair, enclosed rectangles sharing an outline form a table. Each word goes to the cell with the greatest positive overlap. A tie keeps the first match. The exporter never splits a word across cells and drops outside text.

## Fast cell preparation

Suppose a price looks like `-12,50` but selecting it copies `12,50`. The minus sign may be a separate drawing. Trusting the text layer would silently reverse the sign.

In `auto` mode, the extractor compares the boxes around PDF words with the visible marks inside each cell. A detached mark to the left can trigger OCR even when the words cover almost all the ink. The extractor keeps reliable words and skips confirmed blanks. Where words are missing or incomplete, it reads the cell image instead. If a cell seems empty, it can also look for faint text in the original grayscale image.

This check cannot detect every wrong digit inside a plausible word box. Use [the trace](../reference/debug-report.md#trace-files) to compare the original in 01, the cleaned image in 13 and the text source in 14. `--text-mode native` bypasses both ink checks and OCR.

### Border profiles

A thick border can look like `|`. Removing too wide a strip can erase a nearby digit. The cleaner follows the local width of confirmed borders and leaves the grid itself unchanged. A character touching a border can still lose strokes. Compare files 12 and 13 if this happens. See the [border cleanup experiment](experiments/borders.md).

### Selective cell retries

A doubtful reading can get up to two more attempts using different crops or thresholds. A higher confidence alone does not guarantee a better value. File 16 shows the first reading, 17 shows confidence and 18 shows which attempt won. Compare the winner with the original, not just the score.

### Logical column profiles

If a column usually contains numbers, `1O2` may deserve another look. It might also be a valid product code. Neighbors can prompt another OCR attempt but cannot replace `O` with `0`. The comparison uses the [physical grid](../reference/json-output.md#logical-cell-ranges), not the position of a value in a row array. See [why retries must return actual readings](decisions/002-text-evidence.md).

### Scan artifact retries

A gray band crossing a character can change its shape. A band across blank paper is not enough to trigger a retry. The worker compares the original and corrected grayscale crops when a band affects visible strokes. Both alternatives must support the change. The correction does not change the grid, the original PDF or trusted PDF text.

Compare files 01a–01c with 15a to see which cells actually got a retry. See [how to check a correction](experiments/grid.md#scan-artifact-checks).
