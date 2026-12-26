# Measuring extraction quality

[Start here](0_start_here.md) · [Performance](13_performance.md)

[`table_quality`](../tests/quality/main.cpp) is a test-only executable. It is not installed, has no protocol adapter and does not change `pdf_extract_tables` output. The Docker **build** stage includes it and the same OCR models as the runtime image.

## Local workflow

Use Bash from the repository root with `documents/1.pdf`. Stop on any nonzero exit. Keep PDFs, labels, results and reports private: differences can include entire tables. The example uses ignored directories, read-only mounts and a fresh output directory. Save the baseline **before** changing the algorithm. Keep the same input, worker count and OCR models for both runs.

```bash
docker build --target build --progress plain -t pdf-quality:local .
mkdir -p output
run=$(mktemp -d "$PWD/output/quality-XXXXXX")
quality() {
    docker run --rm --network none -e OMP_THREAD_LIMIT=1 -v "$PWD/documents:/data:ro" -v "$run:/run-data:ro" \
        pdf-quality:local /build/bin/table_quality "$@"
}
docker run --rm --network none -e OMP_THREAD_LIMIT=1 -v "$PWD/documents:/data:ro" pdf-quality:local \
    pdf_extract_tables /data/1.pdf 2 > "$run/baseline.json"

# After a change, rebuild the image. Keep the same shell and run directory.
docker build --target build --progress plain -t pdf-quality:local .
quality measure /data/1.pdf 2 > "$run/measurement.json"
# Use ordinary CLI output, not the measurement object, as the comparator input.
docker run --rm --network none -e OMP_THREAD_LIMIT=1 -v "$PWD/documents:/data:ro" pdf-quality:local \
    pdf_extract_tables /data/1.pdf 2 > "$run/actual.json"
quality baseline /run-data/baseline.json /run-data/actual.json > "$run/changes.json"
```

A **baseline** is a previous prediction. Its scores measure agreement, not accuracy. To measure accuracy, independently transcribe the visible table cells, verify every value and border against the PDF, then save the reviewed array as `documents/1.truth.json`. Never promote a run to ground truth automatically. Use the same page range on both sides. Preserve leading zeros, spaces, line breaks, empty strings and ragged rows. For example:

```json
[{"page":1,"table":[["Total"],["Price","0012",""]]}]
```

```bash
quality ground-truth /data/1.truth.json /run-data/actual.json > "$run/accuracy.json"
```

Both comparisons take two standard JSON arrays in page order, **reference first**. `referenceKind` records the caller's choice, not proof of review. Exit code 0 means the report was computed, even if there are differences. Bad arguments, malformed input or processing failures return nonzero. Check the exit code before using redirected output.

## Measurement report

`table_quality measure input.pdf [workers]` runs the fast pipeline once. The [report builder](../tests/quality/report.cpp) runs after extraction. This is a diagnostic object, **not** a protocol envelope or a table array. It contains these fields plus the totals below:

| Field | Meaning |
|---|---|
| `workers` | Requested worker count (1–32, default 2). There are at most as many tasks as source pages. |
| `totalMs` | Elapsed wall time in milliseconds around `measure_pdf`, including document access, worker startup and joins. Excludes report construction and serialization. |
| `retainedPages` | Number of selected pages, including those with no exported tables. |
| `pages` | One record per source page in source order, including rejections. |
| `result` | The ordinary table array parsed from `write_result`. Its formatting in the report can differ from CLI stdout. |

Each `pages` entry has `sourcePage` (original one-based index), `kept` (Boolean), `retainedPage` (one-based count of kept pages so far, or `null` on rejection), `gridMethod` (`"fixed"`, `"adaptive"` or `null` on rejection), `components`, `ms` and the counters below. `ms` is elapsed milliseconds for that page, including waits for the document lock. Workers overlap, so **do not sum page times**. Diagnostic runs can compute structure that ordinary extraction does not need. Use the [CLI comparison](13_performance.md) for timings.

`result[].page` refers to `retainedPage`, not `sourcePage`. For example, if the first page is kept but exports nothing, the second is rejected and the third exports two tables, both tables have `page` 2. A rejected page has no retained index and `components` is `[]`. `gridMethod` describes the selected geometry, not all thresholds tried or the cell OCR preparation.

### Structural evidence

`components` lists connected rule graphs for the chosen grid in analysis order, or `[]` if none. They are not export groups. A component can have zero cells. See [structural evidence](7_pdf_filter_table_pages.md#structural-evidence-in-the-fast-pipeline).

| Component field | Meaning |
|---|---|
| `confidence` | `"unlikely"`, `"ambiguous"` or `"strong"`. Geometry evidence, not an OCR score, probability or rejection rule. |
| `cells` | Reconstructed cells assigned by their snapped upper-left vertex. |
| `sharedBorders` | Split graph edges incident to exactly two cell faces. One side can contribute several edges. This is not a pixel count. |
| `support` | Fraction of graph length with source ink in the repaired mask's tolerance band. Each position along a stroke counts once. |
| `openFraction` | Fraction of graph length with no incident reconstructed cell face. |

Both fractions are dimensionless numbers from 0 to 1, not percentages. They are not complements: a line can have visible ink and no adjacent cell.

### Counters and totals

Each integer below appears on every page and at the top level. A top-level counter is the **sum of that same field** over all source pages. Rejected pages and retained pages without reconstructed cells contribute zero. Counters describe different events, not disjoint sets or guaranteed export success.

| Counter | What counts |
|---|---|
| `detectedCells` | Reconstructed cell interiors before clipping, text decisions or export. |
| `exportedTables` | Actual table objects in `result`. |
| `exportedCells` | Sum of actual exported row lengths, including empty strings. No padding or span expansion. |
| `omittedNativeWords` | PDF word boxes read but not assigned by positive overlap. Excludes OCR boxes, assigned words later replaced and losses during export. No words are read on rejected pages or pages without cells. |
| `nativeCells` | Cells accepted from the PDF text layer without OCR. |
| `skippedEmpty` | Cells skipped after failed ink recovery or because no usable OCR layout was found. Not verified blanks. |
| `ocrCalls` | All cell recognition attempts, including retries. |
| `ocrRetries` | Extra attempts after the first reading. |
| `retriedCells` | Distinct cells tried again once or twice. |
| `recoveredPaleCells` | Apparently blank binary crops where `recover_text` restored ink before layout analysis. This is not OCR or a retry. |
| `recognizedPaleCells` | Pale regions contributing at least one accepted nonempty word after clipping to the cell, before assignment or export. Count once, regardless of which attempt won. |
| `changedRetryCells` | Cells where the selected gray or Otsu retry passed the confidence check and its nonempty text differed from the first reading, before clipping and export. |

**Retry rate:** `ocrCalls - ocrRetries` counts cells sent to OCR. Only for a positive denominator, compute `100 * retriedCells / (ocrCalls - ocrRetries)` percent. Use summed counts for a document rate, not an average of page percentages.

**Pale ink:** recovery can succeed and still yield no layout or accepted words. [Adaptive preparation](8_pdf_add_text_layer.md#fast-cell-preparation) can flag a nonblank cell as pale without recovery. Neither pale counter is necessarily a subset of the other. Dividing them does not give a success rate.

**Changed readings:** compare literal candidate text byte for byte, in OCR iterator order with a single space between words. Do not normalize case, numbers or Unicode. An empty first reading can change to accepted text. Even a rejected low-confidence first reading keeps its literal text for comparison. Better confidence with identical text, losing alternatives, rejected or empty winners and retained first readings do not count. `changedRetryCells` cannot exceed `retriedCells`. A change is not proof of improvement. The report does not include alternate readings, omitted text or page images, but `result` contains document text.

When comparing reports, ignore `totalMs` and `pages[].ms` for stability checks. If worker counts differ, compare `workers` separately. Check common fields exactly, including `result`. Treat fields absent in older reports as unavailable, not zero. Pass only ordinary arrays to the comparison modes.

## Reading a comparison

The [comparator](../tests/quality/compare.cpp) reports counts and ratios, not percentages. All accuracy claims depend on independent labels.

- `expectedTables` and `actualTables` count exported tables, not selected pages. `foundTables` counts matched pairs. `missedTables` and `extraTables` count unmatched tables. Row and cell totals include descendants of missing and extra tables.
- `correctStructureTables` counts pairs on the same retained page with aligned rows and equal widths for each row. `structureAccuracy` divides this by expected tables. Extra tables are reported separately. JSON cannot identify spans beyond their effect on row lengths.
- `cellExactMatch` is `exactCells / expectedCells`, including empty strings. Missing cells fail this metric. `alignedCellExactMatch` only considers paired cells. Check `extraCells` separately.
- `cer` is the sum of per-cell Levenshtein edits divided by the total reference characters **in aligned cells**. UTF-8 code points count once, not once per byte. No case folding, whitespace cleanup or Unicode normalization is applied. Insertions can push CER above 1. Structural omissions do not inflate CER: always check coverage and structure too.
- `numericAccuracy` is the exact string match rate over all numeric reference cells, including missing ones. The syntax accepts ASCII digits, optional sign, optional groups of three separated by spaces and a decimal comma or point. `001` differs from `1`. No value is corrected or converted.
- `filledEmptyCells` counts empty reference strings paired with nonempty text. `lostNonemptyCells` counts nonempty strings paired with empty text or missing entirely. A zero denominator yields `null`, not a perfect score.

The comparator aligns ordered tables, then rows, then cells by minimum edit cost. An exact match costs 0, a gap or substitution 3, and a changed row or table with a shared nonempty item 2. Identical tables can match across page numbers at cost 1 (`page_changed`); different tables on different pages stay separate. Ties favor pairing. This limits cascading errors after a deletion but cannot disambiguate all repeated values, moves or simultaneous layout and OCR changes. Review ambiguous cases visually. Alignment uses quadratic space in the two sequence lengths at each level.

`differences` uses one-based `page`, `table` (within page), `row` and `column` on the reference side, or the actual index for an insertion. `actualPage`, `actualTable`, `actualRow` and `actualColumn` locate the matching output when applicable. `page` is the retained-page index, not the source PDF page. Missing or inapplicable values are `null`; `""` is an existing blank cell. A structural gap produces one entry for the whole missing or extra table, row or cell, not a series of OCR errors. Text types are `text`, `filled_empty` and `lost_text`.

## Binarization checks

The [grid test](../tests/e2e/test_adaptive_grid.cpp) renders six 2×2 grids and seven controls, including a pale outline without dividers. Before adaptive selection, one grid matched exactly, four were missing and one lost a column. After selection, all six matched. Neither version retained any control. The [end-to-end test](../tests/e2e/test_pdf_extract_tables.cpp) checks the exact string and empty neighbor for very pale outlined digits under both dark and pale rules.

A separate historical method comparison used eight 800×480 raster pairs with and without a grid: clean paper, dark gray paper, pale rules, pale digits, a gradient, a shadow, Gaussian noise and low contrast. Each image contained the same digits. We counted four reconstructed cells after denoising and measured the mean pixel F1 against the drawn text mask before denoising. The local methods used a 41-pixel window. No method retained a negative control.

| Method | Four cells | Text pixel F1 |
| --- | ---: | ---: |
| Fixed 180 | 3/8 | 0.413 |
| Otsu | 5/8 | 0.651 |
| Adaptive mean, C = 14 | 8/8 | 0.985 |
| Adaptive Gaussian, C = 14 | 8/8 | 0.956 |
| Sauvola, k = 0.12, R = 128 | 7/8 | 0.750 |

These are synthetic checks, not estimates of OCR accuracy on real documents. The production selector does not run this comparison.

## Quality fixtures

Run the comparison, report and corpus tests in the build image:

```bash
docker run --rm --network none -e OMP_THREAD_LIMIT=1 pdf-quality:local ctest --test-dir /build -R '^quality' --output-on-failure
```

`numericAccuracy` is Numeric Exact Match. The separate `PreservesNativeCodesAndOutlinedNumbersAcrossSpans` fixture has 12 labeled cells, including eight numeric references. It checks a spanning header, a two-row cell, outlined digits and native mixed-script identifiers. Run it alongside `MatchesIndependentLabelsWithParallelWorkers` (13 cells, four numeric references). Both fixtures include native PDF text, so their scores are not OCR-only accuracy. Percentages, dates, currency strings and parenthesized amounts fall outside the numeric metric; use Cell Exact Match to evaluate them when labeled. A byte-for-byte comparison without labels measures stability, not accuracy.

The [synthetic corpus](../tests/e2e/test_quality_corpus.cpp) draws PDFs locally with Cairo and uses hand-written labels. It covers two tables on one page, a merged header, Russian and English, numbers, blanks, and mixed native and pale raster text with intact and broken borders. The original pipeline missed `Item` at the broken border. The test allows only this known omission or full recovery; the reference still includes the cell. The suite also checks repeated signed codes, ragged rows and blank neighbors. [Candidate tests](../tests/unit/test_cell_quality.cpp) distinguish retry confirmations from changed readings. No private PDF is required.

## Damaged rule checks

The [unit fixtures](../tests/unit/test_rule_repair.cpp) use unequal row heights. Five separate cuts affect 1, 2, 4, 2 and 1 cells respectively: an outer edge, a divider, a crossing, a T junction and a corner. A match requires both bounding corners to be within 0.5 PDF points of the hand-drawn cell. An empty string alone is not a match.

| Check | Before | After |
|---|---:|---:|
| Affected cells found at their expected positions | 0/10 | 10/10 |
| Incorrectly split spans | 0/2 | 0/2 |
| Incorrectly joined table pairs | 0/2 | 0/2 |

Each negative control runs in both orientations. These counts describe the fixtures, not a population-wide error rate. The [pipeline test](../tests/e2e/test_adaptive_grid.cpp) checks rejected pages with short and long cuts. The [end-to-end test](../tests/e2e/test_pdf_extract_tables.cpp) checks the exact JSON for two cells containing native text and outlined digits when both top borders are broken.

## Page selection and structural evidence

The [13-page synthetic corpus](../tests/e2e/test_adaptive_grid.cpp) measures `PageResult::kept`, not the number of exported tables. Its six positive pages cover a grid, one row, one column, a merged header, a damaged grid and two neighboring tables. The seven negatives are a decorative rectangle, a page frame, a framed title, a ruled stamp, nested frames, a blank page and an open cross.

| Fast pipeline | TP | FP | FN | TN | Precision | Recall |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Before structural ranking | 6 | 5 | 0 | 2 | 54.55% | 100% |
| With structural ranking | 6 | 5 | 0 | 2 | 54.55% | 100% |

Both versions keep all five closed negative examples. They remain false positives, not new positive labels. Only the stamp has strong structural evidence among those five. The labels do not filter pages. The [tie test](../tests/e2e/test_pdf_extract_tables.cpp) checks a different question: whether the pipeline can keep a pair of connected frames and recover a separate pale row when both passes have the same maximum group size. The row has a shared border; the frames do not.

In a historical comparison on a local 35-page `documents/1.pdf`, visual inspection found a table or continuation on every page. Both versions retained all 35 pages and exported 56 tables with byte-identical JSON. The diagnostic run found a strong component on every page and selected fixed geometry throughout. The repeat runs used two workers with `OMP_THREAD_LIMIT=1`. This positive-only sample checks recall and output stability, not false positives or transcription accuracy.
