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

`table_quality measure input.pdf [workers [orientation-labels.json]]` runs the fast pipeline once. The [report builder](../tests/quality/report.cpp) runs after extraction. This is a diagnostic object, **not** a protocol envelope or a table array. It contains these fields plus the totals below:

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
| `coverage` | Getting the aligned grayscale image, border cleanup, table orientation including probe OCR, any table rotation and cell ink checks in automatic mode |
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

When comparing reports, ignore `totalMs`, `pages[].ms`, `pages[].stageMs` and all `orientationMs` and `elapsedMs` fields for stability checks. If worker counts differ, compare `workers` separately. Check common fields exactly, including `result`. Treat fields absent in older reports as unavailable, not zero. Pass only ordinary arrays to the comparison modes.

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

## Table orientation baseline

The [orientation fixture](../tests/quality/orientation_fixture.cpp) draws each cell once from its text, column and spans. `native.pdf` has selectable text. `scan.pdf` contains only images of the same drawings rendered at 288 DPI, not physical scans. Both use the same PDF page rotations, applied **after** rasterization. The extraction resolution is 300 DPI. The [tests](../tests/e2e/test_orientation_corpus.cpp) check rendered ink against rotated upright ink, page frames, words, labels and representative upright predictions. The pipeline tests also check automatic corrections, ambiguous controls and private trace parity.

| Source pages in each PDF | Content |
| --- | --- |
| 1–4 | Mixed Russian and English invoice at 0°, 90°, 180° and 270° clockwise, with a spanning title, a two-row multiline cell, a date, a percentage, amounts and a blank |
| 5–7 | Same drawing at 90° + 2°, 180° − 2° and 270° + 2° |
| 8–10 | Upright drawing with PDF `/Rotate` of 90°, 180° and 270° |
| 11 | Content 270° and page 90° cancel |
| 12–15 | Numeric strings at all four turns |
| 16–19 | Small symmetric numeric controls at all four turns |
| 20 | Upright body with a vertical header |
| 21 | Upper English table at 180°, lower Russian table at 90° and an unrelated upright heading |

`expected.json` is the ordinary array for **either** PDF. It comes from the authored rows, never from OCR. Each page should be retained, so the expected retained index equals the source page. Keep ragged row lengths, punctuation, newlines and blanks. Check actual retained indices against `measure.pages` before interpreting a mismatch. A square grid can have the right row widths and still read backwards.

`labels.json` follows the authored order, not prediction order. Match by PDF, one-based `sourcePage` and physical table (`id`, rendered `center` in top-left PDF points and `uprightSize` in points). All turns are clockwise. `contentCW` is the quarter turn in the drawing; `pageCW` is the PDF page rotation. `correctionCW` undoes their sum modulo 360 **as rendered**: a displayed 90° table needs 270°, not 90°. Do not apply page metadata again. Keep the signed `skewCW` separate for deskew. `cells` lists the physical cells in authored row order with zero-based upright `row` and `column`, spans and vertical text flags. A row-spanning cell occurs only on its starting row. A label with `informative: false` records the geometric correction but does not claim that the values reveal it. Report these four ambiguous tables separately from the other 18 per PDF. Never infer a decision from matching text alone.

### Checking native orientation evidence

The [native PDF test](../tests/integration/test_native_orientation.cpp) checks the direction of each physical table before OCR. It passes the proposed correction to the table rotation helper and compares the resulting rows with the authored values. This test does not enable correction in the CLI.

Poppler C++ on Debian 12 (22.12) and Ubuntu 24.04 (24.02) exposes `text_box::rotation()` and, with `text_list_include_font`, the glyph writing mode. The word rotation counts clockwise quarter turns **as rendered**. The box is already in top-left PDF points in that frame. Invert the turn once for correction. For example, the same word on pages 2 and 8 has rotation 1 and needs 270°; on page 11 its rotation is 0. Deskew moves the box but does not add another quarter turn.

This is evidence about the PDF text layer, not a measurement of glyph shapes. Use only a recognized quarter turn with horizontal writing mode on the first glyph. Missing font information or vertical writing mode gives no direction. A rotated horizontal label is different from vertical writing. Mixed writing modes within a word, diagonal text and incorrect invisible text layers can be misleading. A tall box alone is not a direction.

`native_orientation` checks the assigned words against the aligned, border-cleaned page. It uses the normal coverage checks except for the search for a detached sign on the left, which requires an upright frame. Final coverage still checks that sign. A cell casts at most one vote, and conflicting known directions in one cell cancel its vote. The winner needs at least five cells and 75% of the reliable cell votes. Its cells must not all intersect one common row or column. The helper abstains on missing words, unknown directions, failed coverage, conflict, sparse or concentrated support. A confirmed 0° is distinct from abstention. The four small symmetric controls have only four cells each, even with native text.

### Selecting cells for image probes

The [sample selector](../src/ocr/orientation_samples.h) takes one physical group and the aligned binary and grayscale images after border cleanup. It returns indices into that group and full interior rectangles in the same pixel frame. It does not read words, run OCR, change either image or decide a turn. A selected cell is not a vote.

The selector skips clipped or tiny interiors and checks grayscale contrast, ink density and ink extent. If the binary image has too little ink, it looks for strokes at least 14 gray levels darker than the lightest pixel. Size and area limits scale with DPI. The benefit of extra ink levels off so a long heading cannot win on length alone. The selector checks connected components only as needed. It looks for at least two nearby compact components that line up on either axis and rejects heavy noise, thin rule remnants and compact marks cut by the crop. Components are not a character count.

Each pick favors rows and columns that overlap fewer previous picks, including spans. If a logical range is missing, the selector compares the physical interiors. It then weighs the distance to the nearest pick relative to the table dimensions and the strength of the ink. The physical index breaks ties. `orientation_batch_end` gives the exclusive end of the first eight samples and then up to four more at a time, stopping at 20 or earlier if the table runs out of usable cells.

The [unit tests](../tests/unit/test_orientation_samples.cpp) compare physical indices after exact turns, check a sparse table at 150, 300 and 600 DPI, and check the first batch on a 32 × 32 grid. The [scan test](../tests/e2e/test_orientation_corpus.cpp) checks the filled cells of the four invoice turns.

On each fixture PDF at 300 DPI, the full list included all 151 filled cells across the 18 informative tables and none of the 11 blanks. The first batches included 144 of those cells. On the four symmetric controls, the selector kept eight of 16 cells and skipped the eight single digits. These counts measure selection, not orientation accuracy. Joined letters, very faint text, crowded paragraphs and text close to a border can also be missed. Repeated marks or short rule fragments can resemble letters. A symmetric number may pass every check without revealing which way is up.

### Estimating the text axis

Each selected crop carries a [text axis hint](../src/ocr/text_axis.h). It reuses the compact component boxes from selection, including those from pale text. It does not read the crop again. For each axis, the helper counts components with a nearby, similarly sized neighbour on **both** sides. It measures gaps and center offsets relative to the larger component height across the proposed line. The winning count must be positive, cover at least a third of the components and be at least three times the other count. A pair alone is not enough. Regular grids of marks and closely spaced parallel lines can confuse this test.

The hint only orders clockwise corrections. Horizontal text suggests 0° and 180° first, vertical text 90° and 270° first. The other two turns remain available if the first pair is inconclusive. An unknown axis calls for all four turns. The [unit tests](../tests/unit/test_text_axis.cpp) check exact turns, misleading crop shapes, mixed runs and the candidate order. The helper does not run OCR or change extraction.

For a separate measurement, we selected cells on the aligned, border-cleaned pages at 300 DPI before applying any quarter turn. We used the labelled turn only to match each physical index to its upright row and column. The expected axis flips for a quarter turn and flips again for a cell marked `vertical`. Results were the same **on each PDF**, native and scan:

- On the 18 informative tables, 139 of 151 selected crops had a hint (92.1%). All 139 agreed with the labels: 70 of 75 horizontal crops and 69 of 76 vertical crops, including the vertical header. First batches alone gave 132 hints for 144 crops, with no wrong axes.
- The 12 unknowns were the percentage in all 11 invoices and `Тула` on page 21. Each had only one aligned center among four or five components.
- On the four symmetric controls, all eight selected `808` crops had the correct axis. The eight lone digits were not selected. The axis cannot tell which end is up.

### Comparing OCR readings of one cell

The [orientation probe](../src/ocr/orientation_probe.h) takes `gray(sample.crop)` from the aligned, border-cleaned page, the axis hint, the current worker's OCR engine and the image DPI. It trims only margins at the lightest gray level and adds a white border (12 pixels at 300 DPI). If even the darkest pixel is too light for layout analysis, it stretches the contrast once. Each exact turn starts with this same crop. The probe checks the layout again in the turned frame and reads the whole padded image at most once. It does not retry, learn column profiles or export words. The result contains one optional clockwise correction, a reason, a separate OCR call count and scores indexed by degrees divided by 90. A missing score means no call. A zero score means OCR ran but gave no support.

The [scoring rules](../src/ocr/orientation_probe.cpp) start with the regular first-pass score, including confidence weighted by UTF-8 code points and penalties for suspicious or sparse fragments. Coverage uses all visible layout ink, including detached marks. Multiply the nonnegative score by coverage and by `0.5 + 0.125 × min(4, useful)`, where `useful` counts letters and digits. With none, the score is zero. Keep punctuation, signs and leading zeros in the literal comparison. Scores are not probabilities.

A vote needs at least two attempts and a winning reading that passes the regular quality checks, with at least two letters or digits making up at least half its characters. Identical winning text at another turn rules out a vote. The preferred pair can stop at a score of 82 or more with a lead of at least 14. Otherwise try the remaining turns, without repeating any. With an unknown axis, try all four from the start. After four turns the minimum score is 72 and the minimum lead is 9. The probe reports empty, weak, symmetric or ambiguous evidence separately from a decisive reading. See the [controlled comparisons](../tests/unit/test_orientation_probe.cpp) and [generated OCR tests](../tests/integration/test_orientation_ocr.cpp).

To calibrate, label the **text** direction independently of the table direction. Split by source document, keeping related rotations together. On the calibration set compare the preferred pair with all four turns, recording score, lead, wrong votes, abstentions and calls. Check short numbers, punctuation, pale scans and symmetric controls separately. Choose the score and lead limits to avoid wrong votes first, then compare abstentions and calls on held-out documents with the same models and DPI. A wrong axis can still produce a convincing pair, and different strings can look alike upside down.

We probed every selected crop on both 300 DPI fixtures, ignoring native words. We used the labelled turn only to match the physical cell and check its direction. The vertical header on page 20 needs 90° even though its table needs 0°. It gave that vote in both files, the only disagreement with the table direction in each. These are cell comparisons, not table decisions or transcription accuracy.

| Informative tables | Selected | Correct votes | Wrong votes | Weak | Ambiguous | Two / four calls | Total calls |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Native | 151 | 135 | 0 | 2 | 14 | 117 / 34 | 370 |
| Scan | 151 | 133 | 0 | 5 | 13 | 123 / 28 | 358 |

On the native fixture the probe abstained on nine percentages, six grouped amounts and one header. On the scan it abstained on ten percentages, three dates, four five-digit numbers and one header. On each PDF the eight additional symmetric controls all produced the same text at opposing turns and no votes, costing 32 calls. The full runs therefore used 402 calls for native and 390 for scan. These synthetic examples are not a validation set for physical scans.

### Deciding one turn per table

The [table decision helper](../src/pipeline/table_orientation.h) checks one physical group after word assignment and border cleanup. A native consensus ends the check before sample selection or OCR. Otherwise the helper starts a new vote count from image probes only. The optional private trace keeps the native evidence separate from the probes. Neither the decision nor the trace stores page pixels or recognized text.

Each distinct sampled cell can supply one vote. Check the first eight cells together, then up to four more at a time until a batch passes, the samples run out or 20 cells have been probed. A partial last batch counts. At least five cells must vote. The unique winner needs at least 70% of the votes and at least twice as many as the runner-up. Agreement is the largest vote count divided by all reliable votes, or zero when none vote. An abstention counts as a sample but not as a vote. With too little evidence the turn stays unknown, not 0°. The [unit tests](../tests/unit/test_table_orientation.cpp) cover ties, threshold boundaries, repeated cells and batch limits.

We ran the helper before any table rotation on all 22 labelled groups in each PDF. We matched each group by source page and physical center. No groups were missing or extra. On **each PDF**, all 18 informative decisions matched: 4/4 at 0°, 4/4 at 90°, 5/5 at 180° and 5/5 at 270° clockwise correction. The two tables on page 21 needed different turns. Only the vertical header on page 20 voted against its table in either file.

- Native: all 151 mapped cells on the informative tables voted. No probes ran.
- Scan: all 18 informative tables passed after eight samples each. Of 144 samples, 128 voted, four were weak and 12 were ambiguous. The probes made 340 OCR calls.
- Symmetric controls: all four per PDF stayed undetermined. The native controls had only four mapped cells each, below the native support threshold. In each PDF the eight sampled cells gave symmetric readings and no votes, costing 32 calls.

These are decisions on related synthetic examples, not measurements of final text quality, throughput or accuracy on physical scans.

### Measuring table orientation

Both `measure` and the [private report](1_build_and_usage.md#debug-report) count physical ruled groups in automatic mode, including those too small to decide. On each page and in the totals, `orientationTables` is the sum of `uprightTables`, `correctedTables` and `undeterminedTables`. `nativeDecisions` counts confirmed turns from PDF words, including 0°. `probeCalls` counts OCR attempts to estimate direction, **not** final readings. Add it to `ocrCalls` for the total number of recognition calls. Groups with fewer than five cells skip both methods because they cannot reach either threshold.

`measure.pages[].orientations` gives the original `group` and its aligned `boundsPt`, method (`native`, `ocr` or `skipped`), status and reason. `correctionCW` is 0 for `upright`, 90, 180 or 270 for `corrected`, and null for `undetermined`. `samples` equals `reliableVotes` plus `abstentions`. `votes` lists the counts at 0°, 90°, 180° and 270°. `agreement` is the largest count divided by reliable votes, or zero without votes. `elapsedMs` covers only the decision, including any probe engine startup. Page and document `orientationMs` sum those times within `coverage`; they exclude rotating the table and can overlap across workers.

Pass a complete `labels.json` for **that PDF** after the worker count to get `orientationQuality`. Without labels there is no score. The [scorer](../tests/quality/orientation_score.cpp) matches each `(sourcePage, id)` by its rendered center in points. Exactly one group on that source page must contain the center and that group must contain no other label center. This suits the centered skew examples. For other deskewed inputs, check that the centers still lie inside the aligned boundaries. A merge, split or overlap can leave unmatched entries on both sides. Inspect `matches` (null `group` means missing), `extras`, `missingTables` and `extraTables` separately from the ordinary array comparison.

- `informative.accuracy` divides exact decisions by **all informative labels**, including missing tables and unknowns as misses. `byCorrectionCW` breaks this down by required turn, not predicted turn.
- `falseRotationRate` divides nonzero turns on informative upright tables by **matched informative upright tables**. `correctionRate` divides exact nonzero corrections by **all informative labels needing a turn**. A wrong nonzero turn is not a success.
- `undeterminedRate` divides unknown decisions by matched groups in that category. `ambiguous` tracks controls separately, without an accuracy score. A missing group is not an abstention. Empty denominators give null.

### Before orientation correction

With the extraction code at `4eca0ba`, each PDF retained all 21 pages and exported all 22 tables and 178 cells. Row widths matched on 13 tables. The comparator matched 55/178 cells for native text and 41/178 for the scan. These are end-to-end matches, not isolated OCR scores: the reversed or transposed tables pair different cells.

Neither PDF matched any of the 14 rotated informative tables exactly. The four upright informative tables matched in the native PDF. Three matched in the scan, including the cancellation case. The scan with a vertical header had three text errors on page 20. Both PDFs matched two of four symmetric controls, including the half turn. These are baseline observations, not acceptance criteria or orientation decisions.

### Automatic orientation results

On **each** authored PDF, the pipeline retained 21/21 pages and matched 22/22 physical groups with no extras. All 18 informative decisions were correct: 4/4 upright, 14/14 corrected, none unknown. The native PDF used 18 native decisions and zero probes. The raster PDF used 144 image samples (128 votes, four weak and 12 ambiguous readings) and 340 probe calls. The four ambiguous controls per file were too small to probe. All remained undetermined. Only the vertical header disagreed with the winning direction in each PDF.

| Required clockwise correction | Native decisions | Scan decisions | Native exact cells | Scan exact cells |
|---|---:|---:|---:|---:|
| 0° | 4/4 | 4/4 | 36/36 | 33/36 |
| 90° | 4/4 | 4/4 | 36/36 | 36/36 |
| 180° | 5/5 | 5/5 | 45/45 | 44/45 |
| 270° | 5/5 | 5/5 | 45/45 | 45/45 |

The 98% decision target was met on these related examples, not established for new documents. There were no false rotations on the eight informative upright tables or either upright ambiguous control. All ten upright arrays matched the old values and structure. The scan still had three incorrect readings on page 20 and one on the corrected English table on page 21. Informative tables matched exactly in 18/18 native and 16/18 scan cases. The controls stayed in physical order: pages 17 and 19 differed from the upright labels, leaving 8/16 control cells correct in each PDF.

- Against the authored arrays, correct structures rose from 13 to 22 of 22 per file. Exact cells rose from 55 to 170 of 178 for native and from 41 to 166 of 178 for scan. Numeric matches rose from 33 and 27 respectively to 81/89 each. Neither result had a missing or extra row or cell, a filled blank or a lost nonempty value. Both preserved the 11 blanks, dates, percentages, signs, grouped amounts, leading zeros and multiline values. The native file still omitted three unrelated PDF words.
- Both files matched the authored table order and all 178 upright logical ranges, including all 22 merged cells, when checked in the actual table frames. The original physical ranges also matched the old trace. Simply rotating those old indices would disagree on 48 ranges per file: six invoices had an extra physical track near the two-row cell. This affects the physical view, not the reindexed export.
- Across both fixtures and four local samples, every one of the 18 ordinary arrays per input and build matched its own build's other runs byte for byte. All 36 separate measurements reproduced the parsed arrays. Both detailed traces for each input reproduced their own CLI bytes. Physical bounds, spans and table export indices were stable over 65 groups and 927 cells. No unturned cell changed text or export position.
- The four local samples had 21 exported tables and 571 cells. Three arrays were unchanged. In the first sample, one table changed from four rows of three cells to three rows of four. The page image is consistent with the 90° clockwise correction. A second sideways table had only one reliable vote and did not turn. These samples have no independent transcription or complete orientation labels. Do not count baseline agreement as accuracy. See [timings](13_performance.md#table-orientation-comparison) for the missed speed target.

### Reproduce the orientation run

Run in Bash from the repository root. Keep the directory private. Use a fresh tag and a new directory, and keep the original input bytes for the next build. The optional page selections below apply only to the corresponding local documents. Omit that loop for a synthetic-only run. Do not copy model predictions into the labels.

```bash
set -euo pipefail
mkdir -p output
run=$(mktemp -d "$PWD/output/orientation-XXXXXX")
image="pdf-orientation:before-${run##*-}"
git rev-parse HEAD > "$run/revision"
git status --short > "$run/status"
git diff HEAD > "$run/changes.patch"
git ls-files --others --exclude-standard -z -- tests src apps | tar -cf "$run/new-sources.tar" --null -T -
docker build --target build --progress plain -t "$image" .
docker image inspect --format '{{.Id}}' "$image" > "$run/image.id"
docker run --rm --network none -u "$(id -u):$(id -g)" -e OMP_THREAD_LIMIT=1 \
    -v "$PWD/documents:/docs:ro" -v "$run:/results" -w /results "$image" bash -ec '
    /build/bin/table_quality orientation-fixture fixture
    mkdir samples
    for pair in 1:1,7,25,33 2:4-7 3:8-11 4:1-4; do
        src=/docs/${pair%:*}.pdf
        test -f "$src" || continue
        printf "%s pages %s\n" "$src" "${pair#*:}"
        sha256sum "$src"
        qpdf --deterministic-id --empty --pages "$src" "${pair#*:}" -- "samples/private-${pair%:*}.pdf"
    done
    sha256sum fixture/* /usr/share/tesseract-ocr/5/tessdata/{rus,eng}.traineddata
    for pdf in fixture/*.pdf samples/*.pdf; do
        test -f "$pdf" || continue
        name=${pdf##*/}; name=${name%.pdf}
        sha256sum "$pdf"
        pdf_extract_tables "$pdf" 2 > "$name.fast.json" 2> "$name.stderr"
        /build/bin/table_quality measure "$pdf" 2 > "$name.measure.json"
    done
    for name in native scan; do
        /build/bin/table_quality ground-truth fixture/expected.json "$name.fast.json" > "$name.score.json"
    done
' > "$run/inputs.log"
```

For the next build, mount that same directory read-only and use a fresh output directory. The following comparison assumes the baseline names from the previous block. Use the same `run` variable and set `after` to the new Release image tag. Run diagnostic commands separately from timed CLI runs.

```bash
check=$(mktemp -d "$PWD/output/orientation-check-XXXXXX")
docker run --rm --network none --cpus=8 --memory=6g --memory-swap=6g \
    -u "$(id -u):$(id -g)" -e OMP_THREAD_LIMIT=1 \
    -v "$run:/before:ro" -v "$check:/results" -w /results "$after" bash -ec '
    q=/build/bin/table_quality
    for pdf in /before/fixture/*.pdf /before/samples/*.pdf; do
        test -f "$pdf" || continue
        name=${pdf##*/}; name=${name%.pdf}
        ln -s "$pdf" "$name.pdf"
        pdf_extract_tables "$name.pdf" 2 > "$name.fast.json"
        "$q" baseline "/before/$name.fast.json" "$name.fast.json" > "$name.changes.json"
        labels=()
        if [[ $pdf == /before/fixture/* ]]; then
            labels=(/before/fixture/labels.json)
            "$q" ground-truth /before/fixture/expected.json "$name.fast.json" > "$name.score.json"
        fi
        "$q" measure "$pdf" 2 "${labels[@]}" > "$name.measure.json"
        pdf_extract_tables_debug "$name.pdf"
        cmp "$name.fast.json" "output/debug/$name/20_result.json"
    done
'
```

Join `orientationQuality.matches` to the trace by source page and group. Compare `exportIndex` with the authored table order. Use `exportPosition` to check each string, including punctuation, blanks and missing values. Compare physical bounds and spans with the baseline trace separately. To check **upright** spans, follow the [frame test](../tests/e2e/test_orientation_corpus.cpp): select the grid, attach words, align and clean the images, then call `rotate_table` with the measured nonzero correction. Match the physical cell to `frame.cells[i]` by its original group index and cell index, not its position in a sorted view. Compare the reindexed starting row, column and spans with the authored cell at the export position. Use the original group if no turn was applied. Do not just rotate the old row and column numbers: the upright frame indexes the transformed geometry again.

For wall time and peak RSS, use the [ordinary CLI benchmark](13_performance.md#compare-two-builds) on **each** saved PDF. Replace its input mount with the absolute path to that PDF and give each side a unique name, for example `before-scan`. Use 8 CPUs, 6 GiB memory with no extra swap, `OMP_THREAD_LIMIT=1`, and one warm-up followed by five timed runs for each of 1, 2 and 4 workers. Record the environment, individual outputs, times and peaks. Repeat `measure` separately at the same worker counts and compare its parsed `result` to ordinary stdout. Check for byte differences across repeats and workers within each build. Compare the two builds with `table_quality baseline` on ordinary arrays, older first. Report agreement only for private inputs without independent labels. Do not mix page samples with whole-document measurements.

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
