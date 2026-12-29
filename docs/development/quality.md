# Measuring extraction quality

**English** · [Русский](../ru/development/quality.md)

[Start here](../getting-started/quickstart.md) · [Performance](performance.md)

**Did the output change?** Compare the old and new JSON arrays with `baseline`. **Is the new output more accurate?** Compare both against a transcription you checked independently with `ground-truth`.

Start with missing and extra tables, then compare row widths and cell values. A run can have zero character errors on the cells it found and still miss an entire page. To investigate a single wrong value, use the [debug trace](../guides/visual-debugging.md) instead.

[`table_quality`](../../tests/quality/main.cpp) is a test-only executable. It is not installed, has no protocol adapter and does not change `pdf_extract_tables` output. The Docker **build** stage includes it and the same OCR models as the runtime image.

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

## Reading a comparison

The [comparator](../../tests/quality/compare.cpp) reports counts and ratios, not percentages. All accuracy claims depend on independent labels.

- `expectedTables` and `actualTables` count exported tables, not selected pages. `foundTables` counts matched pairs. `missedTables` and `extraTables` count unmatched tables. Row and cell totals include descendants of missing and extra tables.
- `correctStructureTables` counts pairs on the same retained page with aligned rows and equal widths for each row. `structureAccuracy` divides this by expected tables. Extra tables are reported separately. JSON cannot identify spans beyond their effect on row lengths.
- `cellExactMatch` is `exactCells / expectedCells`, including empty strings. Missing cells fail this metric. `alignedCellExactMatch` only considers paired cells. Check `extraCells` separately.
- `cer` is the sum of per-cell Levenshtein edits divided by the total reference characters **in aligned cells**. UTF-8 code points count once, not once per byte. No case folding, whitespace cleanup or Unicode normalization is applied. Insertions can push CER above 1. Structural omissions do not inflate CER: always check coverage and structure too.
- `numericAccuracy` is the exact string match rate over all numeric reference cells, including missing ones. The syntax accepts ASCII digits, optional sign, optional groups of three separated by spaces and a decimal comma or point. `001` differs from `1`. No value is corrected or converted.
- `filledEmptyCells` counts empty reference strings paired with nonempty text. `lostNonemptyCells` counts nonempty strings paired with empty text or missing entirely. A zero denominator yields `null`, not a perfect score.

The comparator aligns ordered tables, then rows, then cells by minimum edit cost. An exact match costs 0, a gap or substitution 3, and a changed row or table with a shared nonempty item 2. Identical tables can match across page numbers at cost 1 (`page_changed`); different tables on different pages stay separate. Ties favor pairing. This limits cascading errors after a deletion but cannot disambiguate all repeated values, moves or simultaneous layout and OCR changes. Review ambiguous cases visually. Alignment uses quadratic space in the two sequence lengths at each level.

`differences` uses one-based `page`, `table` (within page), `row` and `column` on the reference side, or the actual index for an insertion. `actualPage`, `actualTable`, `actualRow` and `actualColumn` locate the matching output when applicable. `page` is the retained-page index, not the source PDF page. Missing or inapplicable values are `null`; `""` is an existing blank cell. A structural gap produces one entry for the whole missing or extra table, row or cell, not a series of OCR errors. Text types are `text`, `filled_empty` and `lost_text`.

## Measurement report

`measure` returns an object, not the table array. In `measurement.json`, find the source page in `pages` and follow it through these checks:

1. **Was the page selected?** `status` distinguishes `rejected`, `retainedEmpty` and `exported`. Only retained pages advance the `page` number in `result`.
2. **Did the grid change?** Compare `detectedCells`, `gridMethod` and `gridPath`. Check the cell outlines in the trace before attributing missing text to OCR.
3. **Where did the text come from?** Compare `nativeCells`, `ocrCells` and `skippedCells`. A higher `changedRetryCells` count tells you more readings changed, not that they improved.
4. **Did a table turn?** Look at `orientations`. A probe score measures relative support for a direction, not a probability. A symmetric value such as `808` can give the same reading in opposite directions. An undetermined turn is different from confirmed upright text.

See the [field reference](measurement.md) for units, counters and timing boundaries, and the [orientation experiment](experiments/orientation.md#comparing-ocr-readings-of-one-cell) for scoring and calibration.

## Quality fixtures

Run the comparison, report and corpus tests in the build image:

```bash
docker run --rm --network none -e OMP_THREAD_LIMIT=1 pdf-quality:local ctest --test-dir /build -R '^quality' --output-on-failure
```

`numericAccuracy` is Numeric Exact Match. The separate `PreservesNativeCodesAndOutlinedNumbersAcrossSpans` fixture has 12 labeled cells, including eight numeric references. It checks a spanning header, a two-row cell, outlined digits and native mixed-script identifiers. Run it alongside `MatchesIndependentLabelsWithParallelWorkers` (13 cells, four numeric references). Both fixtures include native PDF text, so their scores are not OCR-only accuracy. Percentages, dates, currency strings and parenthesized amounts fall outside the numeric metric; use Cell Exact Match to evaluate them when labeled. A byte-for-byte comparison without labels measures stability, not accuracy.

The [synthetic corpus](../../tests/e2e/test_quality_corpus.cpp) draws PDFs locally with Cairo and uses hand-written labels. It covers two tables on one page, a merged header, Russian and English, numbers, blanks, and mixed native and pale raster text with intact and broken borders. The original pipeline missed `Item` at the broken border. The test allows only this known omission or full recovery; the reference still includes the cell. The suite also checks repeated signed codes, ragged rows and blank neighbors. [Candidate tests](../../tests/unit/test_cell_quality.cpp) distinguish retry confirmations from changed readings. No private PDF is required.

## Reproduce a specific result

| Question | Fixtures, method and results |
|---|---|
| Do text, scans and mixed pages give the same values? | [Office documents](experiments/office.md) |
| Are sideways tables read in the right order? | [Table orientation](experiments/orientation.md) |
| Which damaged borders can we recover? | [Grid tests and false positives](experiments/grid.md) |
| Can we remove more line pixels without losing digits? | [Border cleanup experiment](experiments/borders.md) |
| Why do the installed tools still need visible borders? | [Vector and borderless experiments](experiments/alternatives.md) |
| Did the change cost time or memory? | [Compare two builds](performance.md) · [Earlier measurements](experiments/performance.md) |
