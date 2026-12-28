# Diagnose an extraction result

[Start here](0_start_here.md) · [Output format](9_pdf_extract_tables_from_text_layer.md#output-contract) · [Debug report](#debug-report) · [Legacy mode](#legacy-debug-pipeline)

Use a **private working directory**. The trace includes page images and discarded readings. Put `input.pdf` there and run the installed command with a relative path:

```sh
pdf_extract_tables_debug input.pdf
```

Check the exit code first. On success, open `output/debug/input/19_final_result.pdf` next to the original. Find the first place the two disagree, then work backwards:

| Symptom | What to check |
|---|---|
| No table, or an extra table | In `report.json`, find `sourcePage` and `status`. Compare the lines in 06 and 07 with the outlines in 08. A closed frame can pass selection without yielding useful cells. |
| Two cells became one | Look at 11. If the divider is missing, compare 02 and 03 with 06. OCR cannot split a cell after the grid is set. |
| Values are in the wrong column | Check spans in 09–11 and `exportPosition` in the report. A merged cell can shift array positions. |
| Table is sideways | Check the votes in 15 and the table's `orientation` in the report. A small or symmetric table may not have enough evidence. Use `auto` for orientation checks. |
| A sign or digit is missing | Compare the original with 12 and 13. Check 14 to see whether the value came from PDF text or OCR. For OCR, compare the first reading in 16 with retries in 18. |
| A scan gives only empty strings | Check `textMode`. Run without `--text-mode native` in a fresh directory. |

For example, if 11 already shows one wide cell instead of two, changing the OCR language cannot bring back the missing divider. If 11 is correct but 13 has lost a minus sign, investigate border removal instead.

## Trace files

Use `pdf_extract_tables_debug <input.pdf> [--text-mode auto|native]`. This runs the same extraction as `pdf_extract_tables input.pdf 1` with the same mode. The default is `auto`. Detailed debug takes no worker count. `--legacy` rejects `--text-mode`.

Detailed debug writes 23 PDFs and two JSON files to `output/debug/input/`. It writes nothing to stdout on success. The directory name comes from the input filename without its last extension. For example, `documents/1.pdf` uses `output/debug/1/`.

| File | What to check |
|---|---|
| `01_grayscale.pdf` | Original 300 DPI grayscale render |
| `01a_detected_artifacts.pdf` | Red highlights on the same render show narrow gray bands that persist across the page. These are possible scan artifacts, not proof of their cause. |
| `01b_artifact_mask.pdf` | White marks the band footprints on black. A black image means no band was confirmed. The mask can cross text or rules. It does not erase any pixels. |
| `01c_corrected_grayscale.pdf` | Compare with 01 before rotation. The preview lightens shadows where local paper samples support a correction. Uncertain areas and pages without bands stay unchanged. Grid selection and first readings still use the original input. See 15a for local OCR retries. |
| `02_binary.pdf` | Fixed threshold before noise removal |
| `03_adaptive_binary.pdf` | Adaptive threshold before noise removal, or a page marked `skipped`. The label identifies the selected candidate. |
| `04_denoised.pdf` | Selected image after noise removal, before rotation |
| `05_deskew.pdf` | Aligned image at its actual size, with the angle in degrees or `no rotation` |

Each PDF has one page per source page in order, even when no tables are found. On the light grid path, files 04 and 05 show the fixed image unchanged and label noise removal and deskew as skipped. Read the label below the image for the source page number. A selected threshold does not mean the page contains a table.

Files 06–11 show the selected grid over the aligned grayscale source, before OCR removes borders. The footer says which threshold won and whether the page was kept. A rejected page can still show lines. A kept page can have no exportable cells.

| File | Color and label key |
|---|---|
| `06_detected_lines.pdf` | Red horizontal lines, blue vertical lines and orange slanted lines. Green dots mark crossings supported by the detected segments and image, not projected extensions. |
| `07_repaired_lines.pdf` | Blue line pixels stayed in the mask. Repair added green pixels and removed red pixels. If repair was skipped, blue shows the original mask. |
| `08_detected_tables.pdf` | Each outline and light fill marks a table. The footer lists the table ID, logical dimensions when known, physical cell count and available structure rating (`strong`, `ambiguous` or `unlikely`). |
| `09_table_rows.pdf` | Colors change between logical rows. Look for `R1`, `R2` and other labels on the left. A range such as `R2–R4` marks a single cell spanning three rows. |
| `10_table_columns.pdf` | Colors change between logical columns. Look for `C1`, `C2` and column ranges at the top. |
| `11_table_cells.pdf` | Neighboring cells have different fills. `R3C2` starts at row 3, column 2. A purple outline marks a merged cell: `2×3` means two rows by three columns. A dashed red outline means no reliable index. |

Table IDs (`T1`, `T2`, …) restart on each page and stay the same across the table views. Row and column numbers start at 1 in each table. Counts use the ends of the known ranges, not the number of cells in the first row. The views do not fill holes or divide merged cells. Labels move or disappear when they would cover text or cross a border. Zoom in to inspect narrow cells and single-pixel repairs.

Files 12–18 show how the extractor read each cell. Match `T1 R3C2` to table 1, row 3, column 2 in files 08–11. If the grid has no reliable logical index, `P3` means the third physical cell in that table, ordered by top edge and then left edge. It does not imply a column number. The IDs include cells that never entered the OCR queue.

| File | What to check |
|---|---|
| `12_removed_borders.pdf` | Red marks the exact pixels selected for erasure on the aligned grayscale image. This mask can differ from the repaired lines in file 07. |
| `13_cleaned.pdf` | The prepared first-pass image, with borders removed and any pale text recovered. No labels cover the pixels. |
| `14_text_source.pdf` | Green: accepted PDF text. Blue: OCR, including pale adaptive input. Orange: OCR after successful pale-text recovery. Gray: skipped, with the reason. A red outline means PDF words were present but rejected, not simply missing. |
| `15_ocr_regions.pdf` | Blue outlines mark tables and first recognition rectangles. Labels name the segmentation mode. Dashed gray outlines mark skipped readings. The bottom band shows each sampled cell's clockwise vote: green `+ support`, red `- dissent`, gray `abstain` or `? vote` if there was no consensus. The footer gives each table's decision. |
| `15a_artifact_ocr_regions.pdf` | The aligned first-pass image with blue outlines around the paired retry crops. Red boxes mark strokes near changed pixels, not the whole stripe. Labels identify physical cells. |
| `16_ocr_result.pdf` | The first reading in a separate grid, before retries. A red outline marks an empty OCR reading or a failed confidence check. Rejected text stays visible. |
| `17_ocr_confidence.pdf` | Green: 90 or higher. Yellow: 75 to below 90. Orange: 50 to below 75. Red: below 50. Blue: PDF text. Gray: skipped. A purple `?` means OCR ran but returned no usable word confidence. |
| `18_ocr_retries.pdf` | Gray: no retry. Green: a retry changed the reading. Yellow: a retry confirmed it. Orange: alternatives were discarded. Numbers show attempt order and `*` marks the selected attempt, even if it failed the final check. Red outlines mark doubtful, rejected or missing results. |

File 17 uses the arithmetic mean of available first-pass word confidences, giving each word equal weight. The label rounds down. This is not the internal candidate score, which also considers ink coverage and other evidence. A changed reading is not necessarily better. Compare files 13, 16 and 18 before trusting a change.

Pages without cells are marked `skipped`. In automatic mode, if there are cells but none need recognition, the views still show their sources and skip reasons. In `native` mode, files 12–18 are marked `skipped: native mode`; check the mapped words in the report instead. Diagnostics never request extra OCR attempts.

| File | What to check |
|---|---|
| `19_final_result.pdf` | Final values on a clean page. Gray rules follow the actual aligned cells, including spans and empty cells. DejaVu Sans text shrinks to fit and stays clipped inside the cell. The footer identifies the source page and says when nothing was exported. |
| `report.json` | [Page, table, cell and OCR details](#debug-report), including alternatives that did not reach the result. |
| `20_result.json` | The ordinary table array from this run. With the same models and one worker, compare it directly with fast stdout, including the final newline. No tables gives `[]`. |

The command refuses an existing run directory, even if empty, and symlinks at any level of the output path. Two inputs with the same stem need separate runs. After an error, the directory and completed diagnostics may remain. Check the exit status and look for `20_result.json`: the command publishes it last, only after it has checked the other files. Do not reuse a failed run directory.

## Debug report

`report.json` is a separate JSON object, not a protocol response. Its `pages` array follows source order. The top-level fields describe this run:

**Synthetic example.** Suppose a blank page precedes a table with a two-column heading. The first cell below it spans two rows. The last row has only one value:

```json
[{"page": 1, "table": [["Итого"], ["A", "001"], ["002"]]}]
```

In the report, source page 1 has `retainedPage: null`. Source page 2 has `retainedPage: 1`. Table `T1` has `exportIndex: 0`. Its `R3C2` has `row: 3`, `column: 2`, `exportPosition: [2, 0]` and `finalText: "002"`. The first value in a ragged row is not necessarily in logical column 1.

### Run totals

| Field | Meaning |
|---|---|
| `input`, `sourcePages`, `retainedPages` | Filename without directories, total source pages and pages kept by selection. A kept page can export nothing. |
| `exportedTables`, `exportedCells` | Objects in `20_result.json` and the sum of their actual row lengths. Empty strings count once. No span expansion or padding. |
| `detectedCells` | Physical cells before text decisions and export. |
| `nativeCells`, `ocrCells`, `skippedCells` | Cells using PDF words, cells sent to OCR at least once, and all other cells. These add up to `detectedCells`. OCR can still return no accepted text. |
| `skippedEmpty` | Confirmed blanks and cells skipped after failed ink recovery or an empty layout. This does not include cells outside the page. |
| `recoveredPaleCells`, `recognizedPaleCells` | Cells where recovery restored ink before layout, and pale regions with accepted words after clipping. Adaptive preparation can flag pale ink without recovery. These counters can overlap. |
| `ocrCalls`, `ocrRetries`, `retriedCells` | All OCR attempts, extra attempts after the first, and distinct cells tried again. `ocrCalls - ocrRetries` equals `ocrCells`. |
| `changedRetryCells` | Cells where the selected retry passed the confidence check and its nonempty raw text differed from the first reading, before clipping. Not a count of corrections. |
| `elapsedMs` | Wall time in milliseconds from opening the trace through PDF publication, including extraction and writing page details. Excludes finishing the JSON files. |

Each page also has the [measurement counters](measurement.md#counters-and-totals), including `mappedWords`, `omittedNativeWords` and `acceptedOcrCells`. The report sums them across pages. See [page decisions](measurement.md#page-decisions-and-timings) for the totals by status, geometry and text source. The trace has no stage timings.

- **Geometry:** `gridPath` is `light` or `full`. `gridFallback` gives the first reason for abandoning the light path or null. It says nothing about whether OCR was needed.
- **Text:** The report uses `textMode: "automatic"` for the CLI value `auto` and `textMode: "native"` for `native`. `textSource` is `native`, `ocr`, `mixed` or `none`, based on words accepted before export. An unsuccessful attempt counts toward `ocrCells`, not `acceptedOcrCells` or the page source. `textLayer` compares [page and assigned words](measurement.md#pdf-word-evidence) before OCR. `coverage` counts [cell decisions](measurement.md#cell-coverage). Both fields are null when not evaluated.

### Coordinates and orientation

Rectangles use `{x, y, width, height}`, with the origin at the top left, x to the right and y down. The footer is outside the frame. Cell and OCR boxes use **aligned page pixels**. Cell borders may fall between pixels. No retry padding or magnification is included. `orientation.boundsPt` uses PDF points in that same frame. The trace maps rotated OCR boxes back to the physical page. Read `exportPosition` for upright order, not the physical row or column.

Each table's `group` is its zero-based physical grid index on `sourcePage`. `orientation` contains the [decision and counts](measurement.md#measuring-table-orientation) or is null when the check does not apply (explicit native mode or virtual cells). `nativeReason` explains the native decision or fallback. `nativeSamples` records mapped cells; `probes` records image samples, never guessed OCR votes for native decisions. `cellIndex` indexes this table's `cells` from zero and `cellId` matches file 15. `voteCW: null` marks an abstention. Each probe gives its aligned `crop`, `axis`, `reason`, `calls` and four `scores` in clockwise order from 0° in steps of 90°. Null means not attempted; zero means attempted without support. Only the deciding method's samples contribute to the tally and overlay.

Each page has `scanArtifacts`, an array in **original, unrotated pixels** as in files 01, 01a, 01b and 01c. It is empty when no band was confirmed. Each entry gives the `orientation` (`vertical` or `horizontal`), enclosing `bounds`, crosswise `width` in pixels and the `spans` whose union forms the mask. `background` is the median local paper brightness (0 is black, 255 is white). `strength` is the median peak brightness drop from that paper in supporting strips, not a confidence score.

### From a source page to a value

- **Page:** `sourcePage` starts at 1. `retainedPage` is null for a rejected page; otherwise it counts kept pages from 1, just like `page` in the result. `status` is `rejected`, `retainedEmpty` or `exported`. `gridMethod` is `fixed` or `adaptive`, even for rejected pages. `adaptiveEvaluated` and `reconstructed` say whether the adaptive candidate was tried and the selected mask went through grid reconstruction. `rotationDegrees` is the applied angle (0 for none). `alignedSize` gives pixel `width` and `height` at `dpi`. `tables` lists physical groups.
- **Table:** `id` matches file 08. `rows` and `columns` use known range ends or null if unknown. `physicalCells` counts entries in `cells`. `structure` is `strong`, `ambiguous`, `unlikely` or null. `exportIndex` is the **zero-based index in the whole result array**, or null for an omitted group. It need not match the table ID.
- **Cell:** `id` matches the overlays within its table. `row` and `column` start at 1. `rowspan` and `colspan` count logical positions. All four are null when there is no reliable range. `bounds` gives the physical box. `exportPosition` is `[rowIndex, valueIndex]`, both **zero-based** inside the exported table. `finalText` is that exact string after word assignment and line grouping. Both fields are null for omitted cells; an exported empty cell has `finalText: ""`.

### Reading a cell

- **Before recognition:** `mappedWords` counts the PDF words in this physical cell. `nativeText` groups them into lines before any rejection, or is null without words. The report replaces malformed UTF-8 bytes with U+FFFD. `coverage` gives the decision and `coverageReason` the specific check. `covered`, `blankInterior`, `inkWithoutWords` and `possiblePaleInk` describe passing words, a verified blank, marks without words and possible faint text. Other reasons follow below. Both coverage fields are null in native mode.
- **Source:** `source` is `native`, `ocr` (attempted, even if rejected) or `skipped`. `nativeRejected` means PDF words were present but failed a check. `nativeRejectionReason` is null otherwise. Possible reasons are `outsidePage`, `noInk`, `replacementCharacter`, `invalidUtf8`, `blankWord`, `invalidBox`, `outsideCell`, `wordWithoutInk`, `overlappingWords`, `uncoveredInk` and `detachedSign`. `recovered` marks successful pale recovery; `pale` marks the pale confidence check.
- **Reading:** `noMappedWords` in native mode means there was no mapped text and OCR was disabled. It does not confirm a blank. Other `outcome` values are `native`, `accepted`, `outside`, `confirmedEmpty`, `recoveryFailed`, `emptyLayout`, `noWords`, `belowConfidence` and `clipped`. `accepted` is true for native text or OCR that contributed words after clipping. `chosenAttempt` indexes `attempts` from **zero**, even for a rejected winner. File 18 numbers the same attempts from 1. Without OCR, the index is null and the array is empty.
- **Attempt:** `mode` is the segmentation mode, `preparation` is `cleaned`, `gray`, `otsu` or `corrected`, and `crop` is the source rectangle. `rawText` joins the candidate words with spaces. Each item in `words` has `text`, `bounds` and `confidence` (null if unavailable). For paired retries, `symbolBounds` records the individual symbol boxes used to check the location of a change. `displayConfidence` is the unrounded mean used by file 17, or null without valid values. `inkCoverage` is the fraction of measured ink covered by the word boxes. `score` is the internal candidate score. `doubtful` and `belowConfidence` record the quality checks. `retryReason` is null on the first attempt, then `doubtful`, `column` or `artifact`.
- **Artifact retry:** `artifact` is null unless the cell had a [paired retry](8_pdf_add_text_layer.md#scan-artifact-retries). Its `evidence` lists stroke rectangles in aligned page pixels. `decision` explains why the worker chose a complete alternative (`localAgreement`), confirmed the first text (`confirmed`) or kept the first attempt (`disagreement`, `weakReading`, `unsupportedEdit` or `duplicateInput`).

## Legacy debug pipeline

```sh
pdf_extract_tables_debug --legacy input.pdf
```

This is also the mode used by version 1 of the JSON protocol. It invokes adjacent executables, without a shell or PATH lookup, in this order:

1. `pdf_enhance_contrast` → `output/contrast_docs/input.pdf`
2. `pdf_denoise` → `output/denoise_docs/input.pdf`
3. `pdf_deskew` → `output/rotated_docs/input.pdf`
4. `pdf_filter_table_pages` → `output/detect_tables_docs/input.pdf`
5. `pdf_add_text_layer` → `output/text_layer_docs/input.pdf`
6. `pdf_extract_tables_from_text_layer` → `output/json_docs/input.json`

Before starting, the command checks all six output paths and helper programs. It stops if an output already exists. If a later step fails, earlier files remain.

If step 4 finds no tables, the command succeeds without saving a filtered PDF or running OCR and export. The pipeline does not draw red lines.

Use a new workspace for each job. Legacy debug mode renders pages again, adds a text layer and reads words back from the PDF. These steps can change the OCR results compared with fast mode.
