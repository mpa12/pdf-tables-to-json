# Measuring extraction quality

`table_quality` is a test-only executable. It is not installed, has no protocol adapter and does not change `pdf_extract_tables` output. The Docker **build** stage includes it and the same OCR models as the runtime image.

## Local workflow

Run from the repository root. Keep PDFs, labels, results and reports private: differences can include entire tables. The example uses ignored directories, read-only mounts and a fresh output directory. Save the baseline **before** changing the algorithm. Keep the same input, worker count and OCR models for both runs.

```bash
docker build --target build --progress plain -t pdf-quality:local .
mkdir -p output
run=$(mktemp -d "$PWD/output/quality-XXXXXX")
quality() {
    docker run --rm -v "$PWD/documents:/data:ro" -v "$run:/run-data:ro" \
        pdf-quality:local /build/bin/table_quality "$@"
}
docker run --rm -v "$PWD/documents:/data:ro" pdf-quality:local \
    pdf_extract_tables /data/1.pdf 2 > "$run/baseline.json"

# After a change, rebuild the image. Keep the same shell and run directory.
docker build --target build --progress plain -t pdf-quality:local .
quality measure /data/1.pdf 2 > "$run/measurement.json"
# Extract the standard table array with jq if available, or use the normal CLI below.
# jq '.result' "$run/measurement.json" > "$run/actual.json"
docker run --rm -v "$PWD/documents:/data:ro" pdf-quality:local \
    pdf_extract_tables /data/1.pdf 2 > "$run/actual.json"
quality baseline /run-data/baseline.json /run-data/actual.json > "$run/changes.json"
```

A **baseline** is a previous prediction. Its scores measure agreement, not accuracy. To measure accuracy, independently transcribe the visible table cells, verify every value and border against the PDF, then save the reviewed array as `documents/1.truth.json`. Never promote a run to ground truth automatically. Use the same page range on both sides. Preserve leading zeros, spaces, line breaks, empty strings and ragged rows. For example:

```json
[{"page":1,"table":[["Total"],["Цена","0012",""]]}]
```

```bash
quality ground-truth /data/1.truth.json /run-data/actual.json > "$run/accuracy.json"
```

Both comparisons take two standard JSON arrays in page order, **reference first**. `referenceKind` records the caller's choice, not proof of review. Exit code 0 means the report was computed, even if there are differences. Bad arguments, malformed input or processing failures return nonzero. Check the exit code before using redirected output.

## Reading a comparison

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

A separate method comparison used eight 800×480 raster pairs with and without a grid: clean paper, dark gray paper, pale rules, pale digits, a gradient, a shadow, Gaussian noise and low contrast. Each image contained the same digits. We counted four reconstructed cells after denoising and measured the mean pixel F1 against the drawn text mask before denoising. The local methods used a 41-pixel window. No method retained a negative control.

| Method | Four cells | Text pixel F1 |
| --- | ---: | ---: |
| Fixed 180 | 3/8 | 0.413 |
| Otsu | 5/8 | 0.651 |
| Adaptive mean, C = 14 | 8/8 | 0.985 |
| Adaptive Gaussian, C = 14 | 8/8 | 0.956 |
| Sauvola, k = 0.12, R = 128 | 7/8 | 0.750 |

These are synthetic checks, not estimates of OCR accuracy on real documents. The production selector does not run this comparison.

## Performance and fixtures

See [fast pipeline benchmarks](13_performance.md) for stage timings, peak memory and output comparisons at one, two and four workers.

`measure` runs the fast pipeline once. `totalMs` measures wall time from opening the input through joining workers, excluding JSON serialization. `pages` lists all source pages, including rejected ones, in source order. Page `ms` includes waiting for the render lock. Parallel times overlap; do not sum them to estimate wall time. Compare repeated runs on an idle machine.

`nativeCells` counts accepted text-layer cells. `skippedEmpty` counts cells classified as blank, not verified blanks. `ocrCalls` includes every Tesseract call. `ocrRetries` counts extra calls and `retriedCells` counts distinct cells that received one or two extra calls. Pale recovery before the first call is not a retry. The retry percentage among OCR cells is `100 * retriedCells / (ocrCalls - ocrRetries)` when the denominator is positive. A changed reading is not a confirmed correction: check it against the source image or independent labels. These decisions precede export. `result` contains the unmodified table array.

```bash
docker run --rm pdf-quality:local ctest --test-dir /build -R '^quality' --output-on-failure
```

`numericAccuracy` is Numeric Exact Match. The separate `PreservesNativeCodesAndOutlinedNumbersAcrossSpans` fixture has 12 labeled cells, including eight numeric references. It checks a spanning header, a two-row cell, outlined digits and native mixed-script identifiers. Run it alongside `MatchesIndependentLabelsWithParallelWorkers` (13 cells, four numeric references). Both fixtures include native PDF text, so their scores are not OCR-only accuracy. Percentages, dates, currency strings and parenthesized amounts fall outside the numeric metric; use Cell Exact Match to evaluate them when labeled. A byte-for-byte comparison without labels measures stability, not accuracy.

The [synthetic corpus](../tests/e2e/test_quality_corpus.cpp) draws PDFs locally with Cairo and uses hand-written labels. It covers two tables on one page, a merged header, Russian and English, numbers, blanks, and mixed native and pale raster text with intact and broken borders. The original pipeline misses `Item` at the broken border. The test allows only this known omission or full recovery; the reference still includes the cell. No private PDF is required.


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

Both versions keep all five closed negative examples. Only the stamp has strong structural evidence among those five. The labels do not filter pages. The [tie test](../tests/e2e/test_pdf_extract_tables.cpp) checks a different question: whether the pipeline can keep a pair of connected frames and recover a separate pale row when both passes have the same maximum group size. The row has a shared border; the frames do not.

On the local 35-page `documents/1.pdf`, visual inspection found a table or continuation on every page. Both versions retained all 35 pages and exported 56 tables with byte-identical JSON. The diagnostic run found a strong component on every page and selected fixed geometry throughout. The repeat runs used two workers with `OMP_THREAD_LIMIT=1`. This positive-only sample checks recall and output stability, not false positives or transcription accuracy.
