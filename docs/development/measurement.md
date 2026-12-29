# Reading a measurement report

**English** · [Русский](../ru/development/measurement.md)

[Run a comparison](quality.md) · [Debug a single document](../guides/visual-debugging.md) · [Orientation labels](experiments/orientation.md#table-orientation-baseline)

## Measurement report

`table_quality measure input.pdf [workers [orientation-labels.json]]` runs the fast pipeline once. The [report builder](../../tests/quality/report.cpp) runs after extraction. This is a diagnostic object, **not** a protocol envelope or a table array. It contains these fields plus the totals below:

| Field | Meaning |
|---|---|
| `workers` | Requested worker count (1–32, default 2). There are at most as many tasks as source pages. |
| `totalMs` | Elapsed wall time in milliseconds around `measure_pdf`, including document access, worker startup and joins. Excludes report construction and serialization. |
| `retainedPages` | Number of selected pages, including those with no exported tables. |
| `pages` | One record per source page in source order, including rejections. |
| `result` | The ordinary table array parsed from `write_result`. Its formatting in the report can differ from CLI stdout. |

The [C++ borderless option](../integration/cpp.md#borderless-tables-c-opt-in) is off in `table_quality` and all installed commands. If enabled in the library, `gridMethod` is `"borderless"` for accepted virtual tables. The `words` time includes the extra read, assessment and grouping on eligible pages. These pages have `textLayer` even if rejected. Unused words count as omitted. Virtual cells have native-only counts and no coverage or OCR, even in automatic mode.

Each `pages` entry has `sourcePage` (original one-based index), `kept` (Boolean), `retainedPage` (one-based count of kept pages so far, or `null` on rejection), `gridMethod` (`"fixed"`, `"adaptive"` or `null` on rejection), `components`, `ms` and the counters below. `ms` is elapsed milliseconds for that page, including waits for the document lock. Workers overlap, so **do not sum page times**. Diagnostic runs can compute structure that ordinary extraction does not need. Use the [CLI comparison](performance.md) for timings.

`result[].page` refers to `retainedPage`, not `sourcePage`. For example, if the first page is kept but exports nothing, the second is rejected and the third exports two tables, both tables have `page` 2. A rejected page has no retained index and `components` is `[]`. `gridMethod` describes the selected geometry, not all thresholds tried or the cell OCR preparation.

`gridPath` records `light` or `full` for every source page, including rejections. `gridFallback` is the first reason the [light candidate](algorithms.md#fast-grid-selection) was ruled out, or `null` if accepted or disabled. For example, `adaptiveEvidence` requires the full comparison even if fixed eventually wins. These fields come from `PageMetrics::grid_decision`. They describe geometry work, not the text source or export success.

### Page decisions and timings

The measurement and [private trace](../reference/debug-report.md#debug-report) share the same page counters and decisions. They are not fields in table JSON or the v1 protocol.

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

`components` lists connected rule graphs for the chosen grid in analysis order, or `[]` if none. They are not export groups. A component can have zero cells. See [structural evidence](algorithms.md#structural-evidence-in-the-fast-pipeline).

| Component field | Meaning |
|---|---|
| `confidence` | `"unlikely"`, `"ambiguous"` or `"strong"`. Geometry evidence, not an OCR score, probability or rejection rule. |
| `cells` | Reconstructed cells assigned by their snapped upper-left vertex. |
| `sharedBorders` | Split graph edges incident to exactly two cell faces. One side can contribute several edges. This is not a pixel count. |
| `support` | Fraction of graph length with source ink in the repaired mask's tolerance band. Each position along a stroke counts once. |
| `openFraction` | Fraction of graph length with no incident reconstructed cell face. |

Both fractions are dimensionless numbers from 0 to 1, not percentages. They are not complements: a line can have visible ink and no adjacent cell.

### PDF word evidence

`measure_pdf` records `PageMetrics::text_layer` in both text modes. By default its JSON field `textLayer` is null on rejected pages and pages without reconstructed cells. The [assessment](../../src/pipeline/text_layer_analysis.cpp) uses the existing PDF word read. It does not change ruled extraction. Each of the two objects below has `quality` (`absent`, `potentiallyUsable` or `suspicious`) and counts for `usable`, `blank`, `invalidBoxes`, `invalidUtf8`, `replacement`, `outsidePage`, `duplicates` and `overlaps`. Do not add the two objects together: they can describe the same words.

- `page` describes words on the original page. It includes counts of blanks and invalid boxes dropped by the PDF reader.
- `assigned` describes only PDF words mapped to grid cells after alignment, before ink checks or OCR. A scan with a selectable heading outside the grid can have plausible page text and no assigned text.

Each word counts once. Blank text alone means `absent`. One plausible word, even a single digit or punctuation mark, is enough for `potentially_usable` if no other word raises a warning. Any warning makes the assessment `suspicious`, even when other words look usable. Reasons include invalid boxes, malformed UTF-8, U+FFFD, less than half the box on the page, exact copies at the same position and heavy overlap. Repeating a value in separate cells is not a duplicate.

The overlap check compares each plausible box with up to 64 earlier boxes sorted by top and left edge. It flags overlap above half the smaller area. It can miss distant neighbors in that order or flag intentional overprinting. The counts describe what Poppler returned, not every glyph in the file. They cannot prove that text is visible, correct or complete, distinguish a blank cell from missing text, or identify the source application or file format. Creator and producer metadata do not enter the assessment.

### Cell coverage

The page field `coverage` counts physical cells by decision: `reliableNative`, `confirmedEmpty`, `missingText`, `incomplete`, `invalidWords` and `uncertain`. These counts add up to `detectedCells` when checked. A null field means coverage was not checked, not that every cell was blank. Document `coverage` sums only checked cells. The private trace also gives each cell's decision and reason.

In automatic mode, `measure_pdf` records `PageMetrics::coverage` after border cleanup and before OCR. Each entry describes one nonempty grid group. `group` is the original grid index, and `cells[i]` describes `grid[group][i]`, not an exported row or column. A merged cell counts once. Use `count(state)` on each table separately. Native mode skips this check.

The [assessment](../../src/pipeline/cell_coverage.cpp) compares aligned PDF word boxes with grayscale ink, or with the selected binary image on adaptive pages. It keeps the original ink thresholds and detached sign check. The result is evidence, not an instruction to run OCR.

| State | Meaning |
| --- | --- |
| `reliable_native` | The words pass the ink and word checks. Matching boxes do not prove correct character encoding or reading order. |
| `confirmed_empty` | No mapped words, no binary ink and a uniformly light interior. |
| `missing_text` | The binary image has marks but no mapped words. Marks need not be characters. |
| `incomplete` | Too much ink lies outside the words, or a detached sign may be missing. |
| `invalid_words` | A word fails a text, box, overlap or visibility check. |
| `uncertain` | There is no usable crop, or a blank ink mask may hide faint content. |

`reason` gives the specific check. Automatic extraction uses `state`, not the original `ink_covered` flag. It keeps reliable words and confirmed blanks. A table with only those two states needs no column profiles, pale recovery or OCR. In other cells the worker drops any partial reading, checks for recoverable ink and attempts OCR only if it finds a usable layout. A scanned table still needs OCR even if a heading or another table has good PDF text.

The [overlap fixture](../../tests/e2e/test_debug_ocr.cpp) draws a white `X` behind `12345`. Both word boxes contain ink, so the old check accepted `12345 X`. The small box lies inside the number box. Automatic extraction now reads that cell once before any retries and returns the visible `12345`. The neighboring `0012` stays native. Explicit native mode still returns both mapped words.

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

**Pale ink:** recovery can succeed and still yield no layout or accepted words. [Adaptive preparation](algorithms.md#fast-cell-preparation) can flag a nonblank cell as pale without recovery. Neither pale counter is necessarily a subset of the other. Dividing them does not give a success rate.

**Changed readings:** compare literal candidate text byte for byte, in OCR iterator order with a single space between words. Do not normalize case, numbers or Unicode. An empty first reading can change to accepted text. Even a rejected low-confidence first reading keeps its literal text for comparison. Better confidence with identical text, losing alternatives, rejected or empty winners and retained first readings do not count. `changedRetryCells` cannot exceed `retriedCells`. A change is not proof of improvement. The report does not include alternate readings, omitted text or page images, but `result` contains document text.

When comparing reports, ignore `totalMs`, `pages[].ms`, `pages[].stageMs` and all `orientationMs` and `elapsedMs` fields for stability checks. If worker counts differ, compare `workers` separately. Check common fields exactly, including `result`. Treat fields absent in older reports as unavailable, not zero. Pass only ordinary arrays to the comparison modes.

### Measuring table orientation

Both `measure` and the [private report](../reference/debug-report.md#debug-report) count physical ruled groups in automatic mode, including those too small to decide. On each page and in the totals, `orientationTables` is the sum of `uprightTables`, `correctedTables` and `undeterminedTables`. `nativeDecisions` counts confirmed turns from PDF words, including 0°. `probeCalls` counts OCR attempts to estimate direction, **not** final readings. Add it to `ocrCalls` for the total number of recognition calls. Groups with fewer than five cells skip both methods because they cannot reach either threshold.

`measure.pages[].orientations` gives the original `group` and its aligned `boundsPt`, method (`native`, `ocr` or `skipped`), status and reason. `correctionCW` is 0 for `upright`, 90, 180 or 270 for `corrected`, and null for `undetermined`. `samples` equals `reliableVotes` plus `abstentions`. `votes` lists the counts at 0°, 90°, 180° and 270°. `agreement` is the largest count divided by reliable votes, or zero without votes. `elapsedMs` covers only the decision, including any probe engine startup. Page and document `orientationMs` sum those times within `coverage`; they exclude rotating the table and can overlap across workers.

Pass a complete `labels.json` for **that PDF** after the worker count to get `orientationQuality`. Without labels there is no score. The [scorer](../../tests/quality/orientation_score.cpp) matches each `(sourcePage, id)` by its rendered center in points. Exactly one group on that source page must contain the center and that group must contain no other label center. This suits the centered skew examples. For other deskewed inputs, check that the centers still lie inside the aligned boundaries. A merge, split or overlap can leave unmatched entries on both sides. Inspect `matches` (null `group` means missing), `extras`, `missingTables` and `extraTables` separately from the ordinary array comparison.

- `informative.accuracy` divides exact decisions by **all informative labels**, including missing tables and unknowns as misses. `byCorrectionCW` breaks this down by required turn, not predicted turn.
- `falseRotationRate` divides nonzero turns on informative upright tables by **matched informative upright tables**. `correctionRate` divides exact nonzero corrections by **all informative labels needing a turn**. A wrong nonzero turn is not a success.
- `undeterminedRate` divides unknown decisions by matched groups in that category. `ambiguous` tracks controls separately, without an accuracy score. A missing group is not an abstention. Empty denominators give null.
