# Table reconstruction and JSON export

[Start here](0_start_here.md) · [OCR](8_pdf_add_text_layer.md) · [Architecture](2_architecture.md)

`pdf_extract_tables_from_text_layer` finds cells by their borders and reads their contents from an **existing PDF text layer**. It does not run OCR. For scans, use `pdf_extract_tables` or add a text layer first.

## Usage and API

With the [Compose service](10_contributing.md#development-environment) running and a searchable `documents/input.pdf`:

```sh
docker compose exec -T pdf-tools pdf_extract_tables_from_text_layer documents/input.pdf
```

Use a relative input path. The command prints progress to stdout and saves the array in `output/json_docs/input.json`. It creates missing directories but never overwrites a file. [Protocol mode](3_cli_json_protocol.md) returns the array as `data` and includes the path to the JSON file.

Header: [`src/tables/pdf_extract_tables_from_text_layer.h`](../src/tables/pdf_extract_tables_from_text_layer.h).

- `parsing::tables_to_json::process_pdf(input)` writes a JSON file.
- `extract_tables(words, image, dpi = 300, stats = nullptr)` returns `vector<Table>` without PDF I/O or diagnostic output. Optional `ExtractionStats` receives the number of omitted words. Word boxes must be in PDF points in the image's top-left coordinate system, at the same DPI used for geometry conversion.
- `extract_page(page, stats = nullptr, has_text = nullptr)` optionally reports extraction statistics and whether usable text was found. The standalone processing wrapper emits warnings; extraction callers choose their own diagnostic policy.
- `Table` is `vector<vector<string>>`; `Word` stores `left`, `top`, `right`, `bottom`, and UTF-8 `text`.

## Output contract

The document result is an array of objects. Each object has:

| Field | Type | Meaning |
|---|---|---|
| `page` | integer | 1-based page number in the PDF being exported |
| `table` | array of row arrays | Detected cells in reading order |
| each cell | string | Text within that cell; `""` when empty |

A page can contain several tables. The tool lists them from top to bottom. If two start at the same height, the left one comes first. A table that continues on another page becomes a separate object.

No tables gives `[]`. A grid without readable text gives empty strings in its cells.

Within each cell, spaces separate words and newlines separate lines. A thin minus just left of a digit string can share its line when their centers are close relative to the digit height. If OCR returns the sign and digits as separate words, the space stays in the output. JSON escapes control characters. Values such as `0012` stay strings with their leading zeros. The tool does not correct OCR mistakes.

A merged cell appears once, in its first row. The output has no placeholders, coordinates, `rowspan` or `colspan`. Rows can have different lengths, so the same index may refer to different columns.

**Which page does `page` refer to?** `pdf_extract_tables_from_text_layer` counts pages in the PDF you give it. Legacy debug mode removes unselected pages before export. Fast mode counts its own retained pages, including any that export no tables. It can select different pages from legacy debug mode. For example, if the detector keeps only pages 3 and 7, they become pages 1 and 2. The result array does not include their original numbers. For fast extraction, use the [debug report](1_build_and_usage.md#debug-report) to map retained pages back to source pages and ragged values back to physical cells.

## Fast grid selection

The [fast selector](../src/pipeline/grid_selection.cpp) works on a single grayscale render. It tries a fixed cutoff of 180 first. Evidence of [faint rules or uneven paper](4_pdf_enhance_contrast.md#fast-pipeline) can trigger a second candidate using the local mean minus 14. This is a geometry decision, separate from local text preparation and OCR retries.

The light path tries the fixed binary image without denoising or deskew. It uses the same detector, mask, repairs and cell reconstruction as the full selector. Neither text mode nor PDF metadata affects this choice. Before trying it, the selector checks the usual adaptive trigger and samples the background. It also checks the page at two ink cutoffs (180 and 240). The second cutoff probes for faint marks, not a second grid reconstruction.

- A request for adaptive comparison, dense or uneven paper, tiny marks, loose rules, irregular outlines, single frames or broken cell borders send the page to full selection. The probe expects rectangular outlines with at least two rectangular holes each. It skips compact glyphs unless their height reaches the vertical line cutoff (2% of the page height). On short pages, such a mark can resemble a rule. The `tallMark` fallback avoids trying the light detector first. The candidate is limited to 512 cells.
- Every nonempty group must have multiple indexed cells and strong structural evidence. Every cell must match one hole at each cutoff within two pixels at both corners. The table counts must agree. Inclined lines, open ends, components without cells, unsupported edges or contact with the page boundary also trigger fallback.
- On failure the worker discards the candidate and runs full selection on the original grayscale pixels. On success it uses the unrotated fixed image. No PDF words are read and no borders are erased until selection is complete. These checks are conservative: even text strokes can look like loose rules. They do not prove that the PDF was digitally generated or that every faint mark was found.

Full selection keeps the original comparison rules:

1. Denoise and align each candidate independently. Detect rules and check the rasterized mask for a qualifying rectangle. If it passes, keep the candidate even if reconstruction later finds no cells.
2. If the check fails, try repair only with at most 512 segments, at least five axis-aligned segments and at least two on each axis. The repaired mask must pass the rectangle check and have a group of at least two cells sharing an enclosing contour.
3. Compare the **largest group**, not total cells. An adaptive group of zero or one never wins. A larger adaptive group of at least two wins. In a multi-cell tie, adaptive wins only if it alone has a [strong component](7_pdf_filter_table_pages.md#structural-evidence-in-the-fast-pipeline). Otherwise keep the fixed result, which may be rejection.

A retained candidate supplies the image, optional transform, repaired mask and indexed grid. By default, fast mode reads native words only if it found cells, maps them into this frame and calls `assign_words`. It [checks ink and runs cell OCR](8_pdf_add_text_layer.md#fast-cell-preparation) as needed. [Column profiles](8_pdf_add_text_layer.md#logical-column-profiles) can request retries, never substitute values. The worker assigns the OCR words to the same grid and calls `export_grid` directly. It does not call `extract_page` or repeat detection.

## Reconstruction algorithm

Standalone `extract_page` renders at 300 DPI, collects Poppler words and calls `extract_tables`. It does not run the fast selector, deskew, check native ink, clean borders for OCR or retry readings. It processes each input page, including frames that a page filter might reject. The fast path shares the reconstruction and export steps below, not the standalone PDF reader.

1. For a PDF, `page_words` drops blank text and nonfinite or nonpositive boxes. For an image, supply words already in its coordinate frame.
2. Detect rule geometry with the shared 2% minimum-projection policy and rasterize it into a mask.
3. Repair narrowly constrained geometry defects before finding cells:
   - [Repair short gaps and junctions](#local-rule-repair) in the geometry mask. Do not close the whole mask or modify the source image.
   - Remove a thin crossing scratch only when neighboring thicker rules and dangling ends provide geometric evidence that it is not a real column divider.
4. Identify closed interior regions, requiring minimum dimensions and at least 85% occupancy of their bounding rectangle. Smooth narrow border notches in the already-enclosed region silhouette, within the 2-point geometry tolerance. Wide cutouts and nonrectangular spans remain invalid.
5. Require a convex, approximately axis-aligned four-corner outline. If coarse contour simplification displaces a corner, retry with finer precision rather than relaxing alignment.
6. Group cells sharing an enclosing contour. Convert boundary centers to PDF points and [index each group separately](#logical-cell-ranges).
7. Assign each word once to the cell with greatest positive intersection area. An equal overlap keeps the first match. Words outside all cells are omitted. Only the standalone wrapper prints the warning.
8. Group cells by their top boundary, sort each row left-to-right, and format each cell's words into lines.

### Logical cell ranges

`reconstruct_grid` calls `index_cells` for each enclosing contour. `GridCell::range` stores the zero-based `row` and `column` and the positive `rowspan` and `colspan`. The covered columns are `[column, column + colspan)`, not the positions of strings in a JSON row. For example, a header above three unequal columns spans three columns even if it is empty. A divider must appear in at least one confirmed cell boundary to count. The algorithm does not infer hidden dividers from text.

For each axis, neighboring contour boxes can overlap slightly at tilted or thick rules. The logical end may move to the neighboring start if the sides share more than 2 points on the other axis, the overlap is at most 4 points (two edge tolerances) and it covers less than half of either cell on that axis. Physical boxes never move.

Sorted sides can follow gradual drift in steps of at most 2 PDF points. A cluster stops before the opposite side of any cell that starts in it. This preserves narrow cells that passed contour validation. Each side keeps its cluster index. Export still uses `grid_edges` with its original 2-point limit from the first coordinate in each cluster.

A row sweep checks for overlapping column intervals without allocating a dense matrix. Cells ending at a row boundary leave before new cells enter. Gaps are allowed. Nonfinite coordinates, nonpositive dimensions or overlapping logical ranges leave the whole group's `range` unset. Other groups are independent. Word assignment and JSON export still use the original geometry and ordering, even for an inconsistent group.

`bounds` stores the physical border centers in PDF points. `interior` is the original contour rectangle in page pixels. In the fast pipeline, `ocr_bounds` records the source pixels used by the selected OCR attempt, before any retry padding or scaling. This is not a guarantee that the reading survived the pale confidence check. It stays empty when OCR is skipped, including cells read from native text. None of these fields are serialized.

### Local rule repair

[Rule repair](../src/tables/rule_repair.cpp) works in both directions after deskewing. It accepts only axis-aligned segments. The shared line detector and rasterizer do not join gaps.

- At a T junction, short ink islands can support an extension up to 6 PDF points. No continuous blank run may exceed half a point and the total missing length may not exceed 2 points. The perpendicular rule must continue on both sides.
- For a blank break between two fragments, require open tips, similar widths (at most a factor of two), matching centerlines within half the thinner stroke or one pixel, and perpendicular edges connected by an existing opposite side. The gap must fit within both 2 points and one eighth of the measured span. A missing crossing can be repaired in both directions.
- A blank T ending needs a divider that already crosses two separated rules. A broken corner needs two tips near the same intersection and a surviving path around the other three sides. A full missing divider has no pair of tips to join.

Cell detection uses geometry, not word content. It cannot infer a table from spaces or fill in missing columns from values. It can repair some gaps in the grid, but not every damaged border.

## Vector rules (synthetic tests only)

**The installed tools still render every page, even in `native` mode.** The project links the public `poppler-cpp` interface from `libpoppler-cpp-dev`. We checked the headers and ran the [PDF probe](../tests/e2e/test_vector_native.cpp) on both [package targets](11_packaging.md): Debian 12 (22.12.0) and Ubuntu 24.04 (24.02.0). `page_rect()` and `orientation()` describe the page, `text_list()` returns word boxes and `page_renderer::render_page()` returns pixels. Neither version exposes a list of painted strokes or fills, their transforms and clips, or the contents of nested Form XObjects. The probe sees a transformed stroke and a thin filled divider in the rendered form. A clip removes part of the grid. A second table stored as an image adds visible rules but no words.

Poppler's [`OutputDev` and other internal interfaces are unstable](https://gitlab.freedesktop.org/poppler/poppler/-/blob/master/README.md). Their private headers are not part of our build requirements. Reading raw content streams would not establish visibility or completeness. We did not add a PDF engine, a dependency or a CLI option.

The [test prototype](../tests/support/vector_grid.cpp) takes a **hand-supplied inventory**, not a PDF. It converts solid strokes and thin filled rectangles to top-left points using the effective crop box, an axis-preserving object transform and a clockwise quarter-turn. It scales stroke width across the rule. It joins only touching or overlapping fragments of equal width on exactly the same centerline. It does not repair even a small blank gap.

The prototype accepts one closed grid with at least two rows and two columns. It stores edges between adjacent intersections, finds rectangular faces and checks every side and internal divider. It needs no page image, pixel mask or ink repair. It uses `index_cells`, `assign_words` and the usual ordered export. An isolated frame, a wide fill, a loose end, a nonrectangular face, an image or a hidden or clipped object rejects the whole candidate. Visibility is supplied by the test. The prototype cannot tell a decorative grid from a real table of the same shape.

Only the synthetic `native` test can bypass rendering. It reads actual PDF words through `DocumentReader` after finding a grid. The other pages go through the ordinary raster pipeline once, with no second copy of the table. `automatic` always uses raster checks because geometry alone cannot verify text coverage. GoogleTest XML records `direct-synthetic`, `raster-reference` or `raster-fallback` and OCR calls per source page. There is no vector mask path. Run both test targets with `ctest --test-dir /build -R '^vector_' --output-on-failure` inside the Docker build image.

### Vector test results

The three-page fixture has a clipped grid, a complete form, and the same form beside an image-only table. The raster reference and both test modes rejected page 1 and exported one table on retained page 1 and two on retained page 2. All nine cell strings matched the labels for each mode, including the empty strings for image-only cells in `native`.

| Test | Page renders | OCR calls | Wall time | Peak RSS |
|---|---:|---:|---:|---:|
| Raster reference, native | 3 | 0 | 646 ms | 105.1 MiB |
| Synthetic inventory, native | 2 | 0 | 503 ms | 105.3 MiB |
| Synthetic inventory, automatic | 3 | 2 | 785 ms | 113.4 MiB |

These are **test process** measurements, not CLI timings. Each case ran in a separate Debian Release process on one logical CPU with `OMP_THREAD_LIMIT=1`. The medians exclude one warm-up and include five runs, fixture creation and process startup. Peak RSS comes from Linux `wait4`. Separate runs counted calls to Poppler `render_page` and Tesseract `Recognize` through dynamic linker bindings with `LD_BIND_NOT=1` and `LD_DEBUG=bindings`. The test skips the cost of obtaining a real inventory. These numbers do not show a speedup on office PDFs.

An additional raster check used eight labelled single-page PDFs: plain and repeated rules, a 0.25-point break, three rotated crop boxes, a clip and a frame. The existing raster pipeline matched seven in `native` and six in `automatic`. Both modes kept the decorative frame as an empty cell. On the 270-degree page, `automatic` read `T` as a dash. Both differences also occurred before the experiment. No production path changed.

## Borderless tables (C++ opt-in)

The fast C++ library can look for a table in aligned PDF words after the ruled selector rejects a page. This is **off by default**. The positional commands, JSON protocol, standalone exporter and legacy pipeline have no switch for it.

```cpp
#include "pipeline/pdf_extract_tables.h"

namespace fast = parsing::process_pdf;
auto pages = fast::process_pdf("input.pdf", 2, fast::TextMode::automatic,
                               fast::Borderless::enabled);
```

`measure_pdf` and `parsing::debug::trace_pdf` take the same final argument. Use `Borderless::disabled` or omit the argument for the usual behavior. Both text modes use **only original PDF words** in virtual cells. The option never enables OCR for a scan without a ruled grid.

- A retained ruled page wins, even if it contains only a fragment or exports no cells. The fallback does not look for a second table beside it. It skips deskewed pages, rotated PDF pages, crop boxes with an offset and pages whose rendered dimensions differ from the expected dimensions by more than one pixel.
- An eligible rejected page costs one extra PDF word read under the document lock, **not another render**. This includes pages that turn out to have no words or no table. The [word check](12_quality.md#pdf-word-evidence) must return `potentially_usable`. It cannot prove that the text is visible, correct or complete. No border removal, ink check, retry or OCR runs on virtual cells.
- The [detector](../src/tables/borderless.cpp) groups words with `make_lines`. It requires 35% common vertical overlap and splits fields at gaps of at least one line height. Rows need similar heights, regular pitch and at least two columns. A clear strip at least 60% of the first line height must separate neighboring columns. Each data column must repeat a left, right, center or estimated decimal position within 45% of a line height.
- Normally at least three data rows must have consistent column types. A leading index, dates, trailing integers and trailing identifiers are not enough on their own. Two data rows need an aligned text header, text labels and two explicit decimal or currency amounts in the last column. Text alone needs at least three single-word columns with distinct left, center and right alignment across the header and data. Two left-aligned text columns are too close to parallel lists.
- In three columns, matching neighbors can support an isolated blank middle cell or a tightly spaced second line in the first column. A centered line above a text header can span at least three columns if it crosses all gutters at the same pitch. Other spans, missing fields, irregular rows and adjacent paragraphs can break detection. Short captions and lists formatted like tables can still fool it.
- The detector places edges in the gaps and keeps the original word boxes. `index_cells` sets logical ranges. The usual exporter orders lines, keeps empty strings and ragged rows, and numbers only retained pages. A rejected candidate does not advance this number. In measurements, `grid_decision.borderless` marks accepted virtual grids. The detailed report shows `gridMethod: "borderless"`, native readings and no OCR attempts. `gridPath` still describes the ruled search.

The lower-level `experimental::borderless(words, ruled)` can combine grids. Only tests pass it a populated ruled grid. The [integration test](../tests/integration/test_borderless_pdf.cpp) checks five partial or absent rule styles and a complete ruled table. The experimental path can replace a matching inner fragment, but overlap and deduplication are not established for arbitrary mixed pages.

### Borderless measurements

Run `docker run --rm --network none pdf-tools:dev-build ctest --test-dir /build -R '^borderless' -V` with the [Docker build image](10_contributing.md#build-and-test). The [corpus test](../tests/e2e/test_borderless_corpus.cpp) generates single-page Cairo PDFs from labels. A full match requires the correct page and every row and string. An incorrect table counts as both an extra prediction and a missed reference. Cells are scored separately at the exact page, table, row and position, including blanks and line breaks. Precision divides exact matches by predictions; recall divides by labels.

| Sample and path | Exact tables | Extra | Missed | Table precision | Table recall | Cell precision | Cell recall |
|---|---:|---:|---:|---:|---:|---:|---:|
| Original 18, words only, before | 7 | 0 | 2 | 7/7 | 7/9 | 78/78 | 78/92 |
| Original 18, words only, now | 8 | 0 | 1 | 8/8 | 8/9 | 84/84 | 84/92 |
| Original 18, fast off | 0 | 1 | 9 | 0/1 | 0/9 | 0/2 | 0/92 |
| Original 18, fast on | 7 | 1 | 2 | 7/8 | 7/9 | 72/74 | 72/92 |
| Expanded 34, words only, before | 9 | 3 | 7 | 9/12 | 9/16 | 102/129 | 102/174 |
| Expanded 34, words only, now | 15 | 0 | 1 | 15/15 | 15/16 | 166/166 | 166/174 |
| Expanded 34, fast off | 0 | 1 | 16 | 0/1 | 0/16 | 0/2 | 0/174 |
| Expanded 34, fast on | 14 | 1 | 2 | 14/15 | 14/16 | 154/156 | 154/174 |

The original word detector missed the two-row price table and the two-column town list. On the expanded sample it also missed mixed-alignment text, short stock records, a blank, a wrap and a spanning title. It returned the title's table without the title, a signature block and repeated dates as extra tables. The updated word detector still misses the towns. In the fast pipeline the interior rules also yield a two-cell fragment instead of the full table. Both settings keep this fragment exactly once. No new virtual table appeared on the 18 negatives, which include prose, lists, parallel columns, contents, dotted leaders, addresses, signatures, dates, page numbers and a blank page.

The separate [office sample](12_quality.md) with a short heading, two irregular data rows, a blank and a wrap is still missed. Five original positives share one layout. These small synthetic examples helped choose the rules; they do not measure accuracy on unseen documents.

A separate call count used the same dynamic linker checks as the vector test, plus Poppler `text_list`. On a one-page, 12-cell text table in automatic mode, turning the option on changed word reads from zero to one and exact cells from zero to 12. Both runs rendered once and made no OCR calls. The missed office sample also cost one extra read. On the five-page ruled office file in native mode, renders stayed at five and word reads rose from four to five: only the rejected first page needed a new read.

## Limitations and diagnostics

- **Missing tables:** Check for missing, pale, dashed, or short borders. Large gaps, skew, and perspective distortion can also prevent the tool from finding cells.
- **Extra or combined tables:** A decorative rectangle can look like a single cell. Nearby or shared borders can join separate tables.
- **Misplaced words:** The tool assigns each word to the cell with the greatest overlap. It never splits a word across cells. Check OCR bounding boxes if words appear in the wrong cell. The tool assumes horizontal, left-to-right text.

If the PDF has no usable text, the tool warns you and leaves cells empty. If a page has no cells to export, it warns you and skips the page. Neither case is an error. Use standalone or legacy debug mode to see warnings. Fast mode hides them.

Invalid/locked PDFs, invalid paths, output conflicts, and rendering/writing failures are errors. File output is published without overwrite after complete serialization; the source is unchanged.

## Tests

[`tests/unit/test_table_extraction.cpp`](../tests/unit/test_table_extraction.cpp) and [`tests/integration/test_pdf_extract_tables_from_text_layer.cpp`](../tests/integration/test_pdf_extract_tables_from_text_layer.cpp) exercise synthetic line masks and generated PDFs: multiline/empty cells, spans, closely spaced rows, adjacent tables, open borders, restricted geometry repairs, UTF-8/JSON serialization, page numbering, and output safety. These tests do not depend on bundled PDF content.

```sh
docker run --rm --network none pdf-tools:dev-build ctest --test-dir /build -R '^pdf_extract_tables_from_text_layer\.' --output-on-failure
```

Additional optional real-document regression tests are described in the [build guide](1_build_and_usage.md); their fixture-specific assertions are not part of this API contract.
