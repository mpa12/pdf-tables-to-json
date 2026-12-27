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

The [C++ borderless option](9_pdf_extract_tables_from_text_layer.md#borderless-tables-c-opt-in) is off in `table_quality` and all installed commands. If enabled in the library, `gridMethod` is `"borderless"` for accepted virtual tables. The `words` time includes the extra read, assessment and grouping on eligible pages. These pages have `textLayer` even if rejected. Unused words count as omitted. Virtual cells have native-only counts and no coverage or OCR, even in automatic mode.

Each `pages` entry has `sourcePage` (original one-based index), `kept` (Boolean), `retainedPage` (one-based count of kept pages so far, or `null` on rejection), `gridMethod` (`"fixed"`, `"adaptive"` or `null` on rejection), `components`, `ms` and the counters below. `ms` is elapsed milliseconds for that page, including waits for the document lock. Workers overlap, so **do not sum page times**. Diagnostic runs can compute structure that ordinary extraction does not need. Use the [CLI comparison](13_performance.md) for timings.

`result[].page` refers to `retainedPage`, not `sourcePage`. For example, if the first page is kept but exports nothing, the second is rejected and the third exports two tables, both tables have `page` 2. A rejected page has no retained index and `components` is `[]`. `gridMethod` describes the selected geometry, not all thresholds tried or the cell OCR preparation.

`gridPath` records `light` or `full` for every source page, including rejections. `gridFallback` is the first reason the [light candidate](9_pdf_extract_tables_from_text_layer.md#fast-grid-selection) was ruled out, or `null` if accepted or disabled. For example, `adaptiveEvidence` requires the full comparison even if fixed eventually wins. These fields come from `PageMetrics::grid_decision`. They describe geometry work, not the text source or export success.

### Page decisions and timings

The measurement and [private trace](1_build_and_usage.md#debug-report) share the same page counters and decisions. They are not fields in table JSON or the v1 protocol.

- `status` is `rejected`, `retainedEmpty` (kept but no exported tables) or `exported`. A table of empty strings still counts as exported. `rejectedPages`, `retainedEmptyPages` and `exportedPages` add up to `sourcePages`. The last two add up to `retainedPages`.
- `lightPages` and `fullPages` also add up to `sourcePages`. `fallbackPages` counts only full selections with a `gridFallback` reason, not every full selection. A light grid can still need OCR.
- `textMode` is the requested `automatic` or `native` mode. The measurement command uses `automatic`. The C++ entry points also support `native`, which keeps mapped PDF words without checking ink or running OCR.
- `textSource` is `native`, `ocr`, `mixed` or `none`. It counts contributions to physical cells **before export**, not the requested mode or the mere presence of PDF words. A failed OCR attempt counts in `ocrCells` but does not contribute a source. The document's `textSourcePages` counts each source page once, including rejected pages under `none`.

Only measurements have `pages[].stageMs`. These elapsed milliseconds cover consecutive parts of one worker's page, not CPU time. A skipped stage has zero time. Do not infer whether OCR ran from the time; check `ocrCalls`.

| Stage | Includes |
| --- | --- |
| `render` | Waiting for the document lock, loading and rendering the page, and copying grayscale pixels |
| `grid` | Trying the light grid, any full selection, scan profiles and structure analysis of the winner |
| `words` | Waiting for and reading PDF words, alignment, assignment, both word assessments and any native-only cell counts |
| `coverage` | Getting the aligned grayscale image, border cleanup and cell ink checks in automatic mode |
| `reading` | Automatic routing, local scan correction, column profiles, pale recovery, layout, any OCR initialization, attempts, retries and clipping |
| `export` | Building the in-memory tables, not writing JSON |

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

### PDF word evidence

`measure_pdf` records `PageMetrics::text_layer` in both text modes. By default its JSON field `textLayer` is null on rejected pages and pages without reconstructed cells. The [assessment](../src/pipeline/text_layer_analysis.cpp) uses the existing PDF word read. It does not change ruled extraction. Each of the two objects below has `quality` (`absent`, `potentiallyUsable` or `suspicious`) and counts for `usable`, `blank`, `invalidBoxes`, `invalidUtf8`, `replacement`, `outsidePage`, `duplicates` and `overlaps`. Do not add the two objects together: they can describe the same words.

- `page` describes words on the original page. It includes counts of blanks and invalid boxes dropped by the PDF reader.
- `assigned` describes only PDF words mapped to grid cells after alignment, before ink checks or OCR. A scan with a selectable heading outside the grid can have plausible page text and no assigned text.

Each word counts once. Blank text alone means `absent`. One plausible word, even a single digit or punctuation mark, is enough for `potentially_usable` if no other word raises a warning. Any warning makes the assessment `suspicious`, even when other words look usable. Reasons include invalid boxes, malformed UTF-8, U+FFFD, less than half the box on the page, exact copies at the same position and heavy overlap. Repeating a value in separate cells is not a duplicate.

The overlap check compares each plausible box with up to 64 earlier boxes sorted by top and left edge. It flags overlap above half the smaller area. It can miss distant neighbors in that order or flag intentional overprinting. The counts describe what Poppler returned, not every glyph in the file. They cannot prove that text is visible, correct or complete, distinguish a blank cell from missing text, or identify the source application or file format. Creator and producer metadata do not enter the assessment.

### Cell coverage

The page field `coverage` counts physical cells by decision: `reliableNative`, `confirmedEmpty`, `missingText`, `incomplete`, `invalidWords` and `uncertain`. These counts add up to `detectedCells` when checked. A null field means coverage was not checked, not that every cell was blank. Document `coverage` sums only checked cells. The private trace also gives each cell's decision and reason.

In automatic mode, `measure_pdf` records `PageMetrics::coverage` after border cleanup and before OCR. Each entry describes one nonempty grid group. `group` is the original grid index, and `cells[i]` describes `grid[group][i]`, not an exported row or column. A merged cell counts once. Use `count(state)` on each table separately. Native mode skips this check.

The [assessment](../src/pipeline/cell_coverage.cpp) compares aligned PDF word boxes with grayscale ink, or with the selected binary image on adaptive pages. It keeps the original ink thresholds and detached sign check. The result is evidence, not an instruction to run OCR.

| State | Meaning |
| --- | --- |
| `reliable_native` | The words pass the ink and word checks. Matching boxes do not prove correct character encoding or reading order. |
| `confirmed_empty` | No mapped words, no binary ink and a uniformly light interior. |
| `missing_text` | The binary image has marks but no mapped words. Marks need not be characters. |
| `incomplete` | Too much ink lies outside the words, or a detached sign may be missing. |
| `invalid_words` | A word fails a text, box, overlap or visibility check. |
| `uncertain` | There is no usable crop, or a blank ink mask may hide faint content. |

`reason` gives the specific check. Automatic extraction uses `state`, not the original `ink_covered` flag. It keeps reliable words and confirmed blanks. A table with only those two states needs no column profiles, pale recovery or OCR. In other cells the worker drops any partial reading, checks for recoverable ink and attempts OCR only if it finds a usable layout. A scanned table still needs OCR even if a heading or another table has good PDF text.

The [overlap fixture](../tests/e2e/test_debug_ocr.cpp) draws a white `X` behind `12345`. Both word boxes contain ink, so the old check accepted `12345 X`. The small box lies inside the number box. Automatic extraction now reads that cell once before any retries and returns the visible `12345`. The neighboring `0012` stays native. Explicit native mode still returns both mapped words.

Shading, decoration and noise can cause false rejections. Missing marks inside a word box or very small marks outside it can cause false accepts.

### Counters and totals

Each integer below appears on every page and at the top level. A top-level counter is the **sum of that same field** over all source pages. Rejected pages and retained pages without reconstructed cells contribute zero. Counters describe different events, not disjoint sets or guaranteed export success.

| Counter | What counts |
|---|---|
| `detectedCells` | Reconstructed cell interiors before clipping, text decisions or export. |
| `exportedTables` | Actual table objects in `result`. |
| `exportedCells` | Sum of actual exported row lengths, including empty strings. No padding or span expansion. |
| `omittedNativeWords` | PDF word boxes read but not assigned by positive overlap. Excludes OCR boxes, assigned words later replaced and losses during export. By default no words are read on rejected pages or pages without cells. |
| `mappedWords` | PDF word boxes assigned to physical cells, including words later rejected. Add `omittedNativeWords` to get all boxes that passed the reader filter. |
| `noMappedWords`, `replacementCells` | Native mode or virtual cells: cells without mapped words and cells containing U+FFFD. Neither count proves text loss. |
| `nativeCells` | Cells accepted from the PDF text layer without OCR. |
| `ocrCells` | Distinct cells tried at least once, including failures. Equals `ocrCalls - ocrRetries`. |
| `acceptedOcrCells` | Subset of `ocrCells` with at least one accepted word after clipping. |
| `skippedCells` | Cells with neither accepted PDF words nor an OCR attempt. `nativeCells + ocrCells + skippedCells` equals `detectedCells`. |
| `skippedEmpty` | Confirmed blanks and cells skipped after failed ink recovery or because no usable OCR layout was found. Not all of these are verified blanks. |
| `ocrCalls` | All cell recognition attempts, including retries. |
| `ocrRetries` | Extra attempts after the first reading. |
| `retriedCells` | Distinct cells tried again once or twice. |
| `recoveredPaleCells` | Apparently blank binary crops where `recover_text` restored ink before layout analysis. This is not OCR or a retry. |
| `recognizedPaleCells` | Pale regions contributing at least one accepted nonempty word after clipping to the cell, before assignment or export. Count once, regardless of which attempt won. |
| `changedRetryCells` | Cells where the selected gray, corrected or Otsu retry passed the confidence check and its nonempty text differed from the first reading, before clipping and export. |

**Retry rate:** `ocrCalls - ocrRetries` counts cells sent to OCR. Only for a positive denominator, compute `100 * retriedCells / (ocrCalls - ocrRetries)` percent. Use summed counts for a document rate, not an average of page percentages.

**Pale ink:** recovery can succeed and still yield no layout or accepted words. [Adaptive preparation](8_pdf_add_text_layer.md#fast-cell-preparation) can flag a nonblank cell as pale without recovery. Neither pale counter is necessarily a subset of the other. Dividing them does not give a success rate.

**Changed readings:** compare literal candidate text byte for byte, in OCR iterator order with a single space between words. Do not normalize case, numbers or Unicode. An empty first reading can change to accepted text. Even a rejected low-confidence first reading keeps its literal text for comparison. Better confidence with identical text, losing alternatives, rejected or empty winners and retained first readings do not count. `changedRetryCells` cannot exceed `retriedCells`. A change is not proof of improvement. The report does not include alternate readings, omitted text or page images, but `result` contains document text.

When comparing reports, ignore `totalMs`, `pages[].ms`, `pages[].stageMs` and the private trace's `elapsedMs` for stability checks. If worker counts differ, compare `workers` separately. Check common fields exactly, including `result`. Treat fields absent in older reports as unavailable, not zero. Pass only ordinary arrays to the comparison modes.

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

## Office-style baseline

The [fixture generator](../tests/quality/office_fixture.cpp) uses Cairo, DejaVu Sans and a fixed PDF creation date. These PDFs are **not** office exports or real scans. The labels come from the strings used to draw the cells, never from a prediction. The [tests](../tests/e2e/test_office_corpus.cpp) check page selection, both corners of every cell within 0.75 PDF points before OCR, and the exact exported strings separately.

`ruled.pdf` starts with a non-table page. Source pages 2–5 repeat the same seven-cell table with a shaded spanning header and thin blue rules. Page 2 has selectable text and a second two-cell table. Page 3 has only pixels. Page 4 adds one selectable heading outside the same scan. Page 5 has a selectable header and first column over a raster grid; the other values are pixels. The visible labels include `0012`, `-12,50`, `1 234,56`, a two-line Russian name and an empty cell. `borderless.pdf` has the same main table without rules or shading. Score it separately.

The fast path matched all five ruled tables, all 30 cells and all 17 numeric strings. It used 11 native cells, made 15 OCR calls without retries, skipped four blanks and omitted the heading. Standalone found the same five structures but matched only 15 cells, including the blanks: it has no OCR for the other 15. Both paths missed the borderless table. That is a missing table, not seven transcription errors. These results describe the synthetic fixture only.

### Release checks

Use the [office corpus](../tests/e2e/test_office_corpus.cpp) for physical cell boundaries, drawing labels and the source of each reading. It also compares the counters from a single observer with a four-worker measurement, separately from table text and timings. The [OCR tests](../tests/e2e/test_debug_ocr.cpp) cover partially selectable numbers and invalid mapped text: when U+FFFD is the only selectable word behind outlined digits, `auto` reads the digits and leaves the neighboring code alone. `native` keeps U+FFFD and makes no OCR attempt.

The [page tests](../tests/e2e/test_page_processing.cpp) check order across rotations, rejected pages and a retained frame that exports nothing. The [CLI tests](../tests/e2e/test_cli_protocol.cpp) compare the default, explicit modes, trace and protocol, including failure before publication. With an empty language directory, both modes read the clean digital grids. On the mixed fixture only `native` succeeded. Automatic extraction failed when it needed OCR, with no partial array or published result.

Against the [office baseline](13_performance.md#release-comparison-with-the-office-baseline), `table_quality baseline` found no missing or extra tables, rows or cells across ten inputs. The ordinary arrays were byte-identical on nine. On eight inputs we also compared physical bounds, logical rows and columns, spans and export positions in the two private traces. All 1,162 cells matched, including 33 spanning cells. A separate drawing with a two-column header, a two-row cell and intact and broken outer rules matched all ten labels and both spans in both builds.

- `ground-truth` matched all 30 ruled cells, 400 clean digital cells, 48 cells in the two-table variations and 13 cells in the partial-text and sign examples. Native mode matched all 400 clean cells but only 15 of 30 ruled cells. It cannot read pixels.
- The only changed array came from 25 positions of the hidden white `X` described above. With the visible digits as labels, exact matches rose from 41 to 48 of 50 cells. Seven more cells went to OCR (16 → 23 calls, no retries). Two readings still included the hidden letter. No previously correct value changed.
- Both builds missed the borderless table. The [closed frame controls](#page-selection-and-structural-evidence) still include five false positives. The local Word and scan arrays matched (506 and 115 cells), but neither has independent labels. The two optional [external regressions](../tests/regression/README.md) were unavailable.

### Repeat the run

Use a new build tag and directory for each run. Run from the repository root in Bash. After C++ edits, check formatting in the [analysis image](10_contributing.md#formatting) before building. Keep the tag, image ID, revision and any uncommitted changes with the results.

```bash
set -e
mkdir -p output
run=$(mktemp -d "$PWD/output/office-XXXXXX")
image="pdf-office:baseline-${run##*-}"
git rev-parse HEAD > "$run/revision"
git status --short > "$run/status"
docker build --target build --progress plain -t "$image" .
docker image inspect --format '{{.Id}}' "$image" > "$run/image.id"
docker run --rm --network none -u "$(id -u):$(id -g)" -e OMP_THREAD_LIMIT=1 \
    -v "$run:/results" -w /results "$image" bash -ec '
    q=/build/bin/table_quality
    "$q" office-fixture sample
    cd sample
    sha256sum *.pdf *.json /usr/share/tesseract-ocr/5/tessdata/{rus,eng}.traineddata > hashes
    for name in ruled borderless; do
        pdf_extract_tables "$name.pdf" 2 > "$name.fast.json"
        "$q" measure "$name.pdf" 2 > "$name.measure.json"
        pdf_extract_tables_from_text_layer "$name.pdf" > "$name.log" 2> "$name.stderr"
    done
    "$q" ground-truth retained.json ruled.fast.json > ruled.score.json
    "$q" ground-truth source.json output/json_docs/ruled.json > standalone.score.json
    "$q" ground-truth borderless.json borderless.fast.json > borderless.score.json
    "$q" ground-truth borderless.json output/json_docs/borderless.json > borderless.standalone.json
'
```

The generator refuses an existing directory. Fast `retained.json` expects pages 1–4. Standalone `source.json` expects pages 2–5. The standalone command needs a relative path, writes progress to stdout and publishes its array under `output/json_docs/`. It cannot read raster text. Do not remove the pixel-only values from its visible reference. Check `kept` first, then `detectedCells`, `exportedTables`, `correctStructureTables` and finally `differences`. A rejected page, a missing cell and a wrong string are different failures. Compare `measure.result` with parsed fast stdout, not with standalone stdout.

For wall time and peak RSS follow [Compare two builds](13_performance.md#compare-two-builds), using the saved `sample/ruled.pdf` as the read-only `/input.pdf` mount. Use the same input bytes, 300 DPI, `rus+eng` models, `OMP_THREAD_LIMIT=1` and worker counts on both sides. Use `table_quality baseline` on the two ordinary fast arrays to check stability. Compare standalone files with other standalone files, not with retained-page arrays.

### Optional real exports

Use only authorized files. Save an actual export from Word, LibreOffice, Excel or 1C and a matching scan in ignored `documents/`. Record the application, version, export options, scan resolution, file hashes, page ranges and order. Check that the pages and values match visually. A creator field alone does not establish that the PDF is an unmodified export. Note any later processing. Do not call a rasterized export a physical scan.

For each input use a fresh ignored run directory. Mount the PDF read-only as `/results/input.pdf` with the working directory `/results`. Repeat the two CLI runs and `measure` above for `input.pdf`. Keep predictions, labels, stderr, differences and measurements private in `output/`. With no independent labels, report counts and agreement only. For accuracy, review the visible rows, merged boundaries, blanks and non-table pages independently for each input. Keep a source-page reference and an expected retained-page reference. Do not derive either from the pages the algorithm happened to select. For cross-tool comparisons without labels, map a copy of the fast array back to `sourcePage` using non-null `retainedPage` values in that same run's report. No external files are required in CI.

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

## Scan artifact checks

The [CLI test](../tests/e2e/test_cli_protocol.cpp) draws the same two-row grid twice. The second page has a vertical shadow through `30` and `80` and a horizontal shadow through `80`, `3 000 000` and `-30,50`. The clear `123 456` and the blank cell are controls. The digits are outlines, not selectable PDF text. The test checks the exact strings, row widths, cell bounds and retry routing. It compares ordinary output with the detailed result and checks the public protocol separately.

For a private comparison, keep the full [debug reports](1_build_and_usage.md#debug-report) from both builds. Check `sourcePage` and `retainedPage` before matching tables. Compare physical bounds, logical ranges, spans and export positions even if all row lengths agree. Use `exportIndex` and `exportPosition` to find the exported string. Logical column numbers need not match positions in a ragged row.

- Count pages with `scanArtifacts` separately from cells with a non-null `artifact`. A detected band need not cross a glyph. Compare views 01a–01c with the original render, and view 15a with the aligned OCR image.
- An affected cell has a first attempt and two alternatives, `gray` and `corrected`. Both retries should say `artifact`. They can replace retries that were already needed, so the increase in `ocrCalls` need not equal twice the affected count. Compare the attempt history of unaffected cells as well as document totals.
- Check the winning text and surrounding punctuation against the original PDF. Two alternatives can agree on an unsupported change. The worker keeps the first reading in that case, even if it is wrong. The numeric metric does not cover digits inside headers. Unchanged empty cells and unchanged `omittedNativeWords` do not rule out previously missed text.

## Light grid checks

The [adaptive grid suite](../tests/e2e/test_adaptive_grid.cpp) compares the selected image, mask and tables with full selection on the same grayscale pixels. It checks two adjacent tables, a pale or broken second table, an open rule, a shadow, a slight tilt and a small mark. The [page suite](../tests/e2e/test_page_processing.cpp) checks both text modes with an observer, a retained frame, a rejected page and two exported rows.

A separate local ten-page drawing used different page widths to count individual render calls. It had two text-only pages and eight pages with two tables each, including pale rules, a cut, rotation, outlined digits, thin rules and shading. Four pages used the light path. Both builds matched all 16 tables and 48 cells against the drawing labels. Each source page rendered once per run in the ordinary CLI, detailed trace and measurement tool. See [timings and limits](13_performance.md#light-grid-comparison).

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
