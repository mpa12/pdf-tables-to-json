# Finding grids on scans and digital pages

**English** · [Русский](../../ru/development/experiments/grid.md)

[Quality guide](../quality.md) · [How selection works](../../guides/filter-pages.md)

## Binarization checks

The [grid test](../../../tests/e2e/test_adaptive_grid.cpp) renders six 2×2 grids and seven controls, including a pale outline without dividers. Before adaptive selection, one grid matched exactly, four were missing and one lost a column. After selection, all six matched. Neither version retained any control. The [end-to-end test](../../../tests/e2e/test_pdf_extract_tables.cpp) checks the exact string and empty neighbor for very pale outlined digits under both dark and pale rules.

A separate historical method comparison used eight 800×480 raster pairs with and without a grid: clean paper, dark gray paper, pale rules, pale digits, a gradient, a shadow, Gaussian noise and low contrast. Each image contained the same digits. We counted four reconstructed cells after denoising and measured the mean pixel F1 against the drawn text mask before denoising. The local methods used a 41-pixel window. No method retained a negative control.

| Method | Four cells | Text pixel F1 |
| --- | ---: | ---: |
| Fixed 180 | 3/8 | 0.413 |
| Otsu | 5/8 | 0.651 |
| Adaptive mean, C = 14 | 8/8 | 0.985 |
| Adaptive Gaussian, C = 14 | 8/8 | 0.956 |
| Sauvola, k = 0.12, R = 128 | 7/8 | 0.750 |

These are synthetic checks, not estimates of OCR accuracy on real documents. The production selector does not run this comparison.

## Scan artifact checks

The [CLI test](../../../tests/e2e/test_cli_protocol.cpp) draws the same two-row grid twice. The second page has a vertical shadow through `30` and `80` and a horizontal shadow through `80`, `3 000 000` and `-30,50`. The clear `123 456` and the blank cell are controls. The digits are outlines, not selectable PDF text. The test checks the exact strings, row widths, cell bounds and retry routing. It compares ordinary output with the detailed result and checks the public protocol separately.

For a private comparison, keep the full [debug reports](../../reference/debug-report.md#debug-report) from both builds. Check `sourcePage` and `retainedPage` before matching tables. Compare physical bounds, logical ranges, spans and export positions even if all row lengths agree. Use `exportIndex` and `exportPosition` to find the exported string. Logical column numbers need not match positions in a ragged row.

- Count pages with `scanArtifacts` separately from cells with a non-null `artifact`. A detected band need not cross a glyph. Compare views 01a–01c with the original render, and view 15a with the aligned OCR image.
- An affected cell has a first attempt and two alternatives, `gray` and `corrected`. Both retries should say `artifact`. They can replace retries that were already needed, so the increase in `ocrCalls` need not equal twice the affected count. Compare the attempt history of unaffected cells as well as document totals.
- Check the winning text and surrounding punctuation against the original PDF. Two alternatives can agree on an unsupported change. The worker keeps the first reading in that case, even if it is wrong. The numeric metric does not cover digits inside headers. Unchanged empty cells and unchanged `omittedNativeWords` do not rule out previously missed text.

## Light grid checks

The [adaptive grid suite](../../../tests/e2e/test_adaptive_grid.cpp) compares the selected image, mask and tables with full selection on the same grayscale pixels. It checks two adjacent tables, a pale or broken second table, an open rule, a shadow, a slight tilt and a small mark. The [page suite](../../../tests/e2e/test_page_processing.cpp) checks both text modes with an observer, a retained frame, a rejected page and two exported rows.

A separate local ten-page drawing used different page widths to count individual render calls. It had two text-only pages and eight pages with two tables each, including pale rules, a cut, rotation, outlined digits, thin rules and shading. Four pages used the light path. Both builds matched all 16 tables and 48 cells against the drawing labels. Each source page rendered once per run in the ordinary CLI, detailed trace and measurement tool. See [timings and limits](performance.md#light-grid-comparison).

## Damaged rule checks

The [unit fixtures](../../../tests/unit/test_rule_repair.cpp) use unequal row heights. Five separate cuts affect 1, 2, 4, 2 and 1 cells respectively: an outer edge, a divider, a crossing, a T junction and a corner. A match requires both bounding corners to be within 0.5 PDF points of the hand-drawn cell. An empty string alone is not a match.

| Check | Before | After |
|---|---:|---:|
| Affected cells found at their expected positions | 0/10 | 10/10 |
| Incorrectly split spans | 0/2 | 0/2 |
| Incorrectly joined table pairs | 0/2 | 0/2 |

Each negative control runs in both orientations. These counts describe the fixtures, not a population-wide error rate. The [pipeline test](../../../tests/e2e/test_adaptive_grid.cpp) checks rejected pages with short and long cuts. The [end-to-end test](../../../tests/e2e/test_pdf_extract_tables.cpp) checks the exact JSON for two cells containing native text and outlined digits when both top borders are broken.

## Page selection and structural evidence

The [13-page synthetic corpus](../../../tests/e2e/test_adaptive_grid.cpp) measures `PageResult::kept`, not the number of exported tables. Its six positive pages cover a grid, one row, one column, a merged header, a damaged grid and two neighboring tables. The seven negatives are a decorative rectangle, a page frame, a framed title, a ruled stamp, nested frames, a blank page and an open cross.

| Fast pipeline | TP | FP | FN | TN | Precision | Recall |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Before structural ranking | 6 | 5 | 0 | 2 | 54.55% | 100% |
| With structural ranking | 6 | 5 | 0 | 2 | 54.55% | 100% |

Both versions keep all five closed negative examples. They remain false positives, not new positive labels. Only the stamp has strong structural evidence among those five. The labels do not filter pages. The [tie test](../../../tests/e2e/test_pdf_extract_tables.cpp) checks a different question: whether the pipeline can keep a pair of connected frames and recover a separate pale row when both passes have the same maximum group size. The row has a shared border; the frames do not.

In a historical comparison on a local 35-page `documents/1.pdf`, visual inspection found a table or continuation on every page. Both versions retained all 35 pages and exported 56 tables with byte-identical JSON. The diagnostic run found a strong component on every page and selected fixed geometry throughout. The repeat runs used two workers with `OMP_THREAD_LIMIT=1`. This positive-only sample checks recall and output stability, not false positives or transcription accuracy.
