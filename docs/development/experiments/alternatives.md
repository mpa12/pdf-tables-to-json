# Alternatives to raster grid detection

**English** · [Русский](../../ru/development/experiments/alternatives.md)

[Using the C++ fallback](../../integration/cpp.md#borderless-tables-c-opt-in) · [Quality guide](../quality.md)

## Vector rules (synthetic tests only)

**The installed tools still render every page, even in `native` mode.** The project links the public `poppler-cpp` interface from `libpoppler-cpp-dev`. We checked the headers and ran the [PDF probe](../../../tests/e2e/test_vector_native.cpp) on both [package targets](../packaging.md): Debian 12 (22.12.0) and Ubuntu 24.04 (24.02.0). `page_rect()` and `orientation()` describe the page, `text_list()` returns word boxes and `page_renderer::render_page()` returns pixels. Neither version exposes a list of painted strokes or fills, their transforms and clips, or the contents of nested Form XObjects. The probe sees a transformed stroke and a thin filled divider in the rendered form. A clip removes part of the grid. A second table stored as an image adds visible rules but no words.

Poppler's [`OutputDev` and other internal interfaces are unstable](https://gitlab.freedesktop.org/poppler/poppler/-/blob/master/README.md). Their private headers are not part of our build requirements. Reading raw content streams would not establish visibility or completeness. We did not add a PDF engine, a dependency or a CLI option.

The [test prototype](../../../tests/support/vector_grid.cpp) takes a **hand-supplied inventory**, not a PDF. It converts solid strokes and thin filled rectangles to top-left points using the effective crop box, an axis-preserving object transform and a clockwise quarter-turn. It scales stroke width across the rule. It joins only touching or overlapping fragments of equal width on exactly the same centerline. It does not repair even a small blank gap.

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

## Borderless tables

- A retained ruled page wins, even if it contains only a fragment or exports no cells. The fallback does not look for a second table beside it. It skips deskewed pages, rotated PDF pages, crop boxes with an offset and pages whose rendered dimensions differ from the expected dimensions by more than one pixel.
- An eligible rejected page costs one extra PDF word read under the document lock, **not another render**. This includes pages that turn out to have no words or no table. The [word check](../measurement.md#pdf-word-evidence) must return `potentially_usable`. It cannot prove that the text is visible, correct or complete. No border removal, ink check, retry or OCR runs on virtual cells.
- The [detector](../../../src/tables/borderless.cpp) groups words with `make_lines`. It requires 35% common vertical overlap and splits fields at gaps of at least one line height. Rows need similar heights, regular pitch and at least two columns. A clear strip at least 60% of the first line height must separate neighboring columns. Each data column must repeat a left, right, center or estimated decimal position within 45% of a line height.
- Normally at least three data rows must have consistent column types. A leading index, dates, trailing integers and trailing identifiers are not enough on their own. Two data rows need an aligned text header, text labels and two explicit decimal or currency amounts in the last column. Text alone needs at least three single-word columns with distinct left, center and right alignment across the header and data. Two left-aligned text columns are too close to parallel lists.
- In three columns, matching neighbors can support an isolated blank middle cell or a tightly spaced second line in the first column. A centered line above a text header can span at least three columns if it crosses all gutters at the same pitch. Other spans, missing fields, irregular rows and adjacent paragraphs can break detection. Short captions and lists formatted like tables can still fool it.
- The detector places edges in the gaps and keeps the original word boxes. `index_cells` sets logical ranges. The usual exporter orders lines, keeps empty strings and ragged rows, and numbers only retained pages. A rejected candidate does not advance this number. In measurements, `grid_decision.borderless` marks accepted virtual grids. The detailed report shows `gridMethod: "borderless"`, native readings and no OCR attempts. `gridPath` still describes the ruled search.

The lower-level `experimental::borderless(words, ruled)` can combine grids. Only tests pass it a populated ruled grid. The [integration test](../../../tests/integration/test_borderless_pdf.cpp) checks five partial or absent rule styles and a complete ruled table. The experimental path can replace a matching inner fragment, but overlap and deduplication are not established for arbitrary mixed pages.

### Borderless measurements

Run `docker run --rm --network none pdf-tools:dev-build ctest --test-dir /build -R '^borderless' -V` with the [Docker build image](../contributing.md#build-and-test). The [corpus test](../../../tests/e2e/test_borderless_corpus.cpp) generates single-page Cairo PDFs from labels. A full match requires the correct page and every row and string. An incorrect table counts as both an extra prediction and a missed reference. Cells are scored separately at the exact page, table, row and position, including blanks and line breaks. Precision divides exact matches by predictions; recall divides by labels.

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

The separate [office sample](office.md) with a short heading, two irregular data rows, a blank and a wrap is still missed. Five original positives share one layout. These small synthetic examples helped choose the rules; they do not measure accuracy on unseen documents.

A separate call count used the same dynamic linker checks as the vector test, plus Poppler `text_list`. On a one-page, 12-cell text table in automatic mode, turning the option on changed word reads from zero to one and exact cells from zero to 12. Both runs rendered once and made no OCR calls. The missed office sample also cost one extra read. On the five-page ruled office file in native mode, renders stayed at five and word reads rose from four to five: only the rejected first page needed a new read.
