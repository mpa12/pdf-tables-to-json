# Region OCR and searchable text layers

[Start here](0_start_here.md) · [Architecture](2_architecture.md) · [Table export](9_pdf_extract_tables_from_text_layer.md)

Choose the OCR path by the output you need:

| Entry point | Regions read | Result |
|---|---|---|
| `pdf_add_text_layer` | Outside text and each readable cell, one pass | Source PDF with an invisible text overlay |
| `recognize_image` | Outside text and each readable cell, one pass | Words in memory |
| Fast `pdf_extract_tables` in `auto` mode via `recognize_cells` | Only cells without usable native words, with selective retries | Tables in memory, then JSON |
| `pdf_extract_tables input.pdf --text-mode native` | No OCR or ink checks. Only mapped PDF words. | Same table format, with empty strings for image-only cells |

[Standalone text-layer export](9_pdf_extract_tables_from_text_layer.md) only reads existing PDF words. It never starts Tesseract.

## CLI and file API

With the [Compose service](10_contributing.md#development-environment) running, choose one command:

```sh
docker compose exec -T pdf-tools pdf_add_text_layer documents/input.pdf
# Alternative: English only, in a fresh workspace.
docker compose exec -T pdf-tools pdf_add_text_layer documents/input.pdf eng
```

Use a relative input path. Both examples write to `output/text_layer_docs/input.pdf`. The tool never overwrites an existing file.

Install the Tesseract models for the languages you select. The default is `rus+eng`. To read English alone, pass `eng`.

In protocol mode, set `options.languages` to one or more identifiers separated by `+`. Each identifier must contain at least one character. Use only ASCII letters, digits, and underscores.

[`text_layer_pdf_core`](../src/ocr/pdf_add_text_layer.h) provides `parsing::text_layer_pdf::process_pdf(input, languages = "rus+eng")`. It requires `qpdf` on `PATH`. The fast CLI links [cell recognition](../src/ocr/cell_recognition.h) directly and uses `rus+eng`. It has no language argument.

## Region discovery and cleanup

Standalone PDF assembly and `recognize_image` share [`prepare_page`](../src/ocr/border_cleanup.cpp). This is separate from the [fast grid selector](9_pdf_extract_tables_from_text_layer.md#fast-grid-selection).

1. Render the PDF at 300 DPI or use the supplied image and DPI. Use BGR for rule detection and RGB for OCR. Detect rules with the shared 2% length policy.
2. Apply the same [local rule repairs](9_pdf_extract_tables_from_text_layer.md#local-rule-repair) and scratch removal as export before finding closed, approximately axis-aligned rectangular interior regions. `find_cells` rejects overlapping rectangles and sorts the remaining holes by top, then left. Its checks differ from export, so the two cell lists need not match. Missing internal rules can produce merged cells; text spacing does not invent separators.
3. Reuse the detected segments and cell contours. For outside OCR, select long rules by their projection (at least 10% of the page dimension) from the same detection pass. This subset can differ from a separate 10% detection pass because the detector also resolves overlapping segments.
4. `PreparedPage` owns the cleaned RGB image and a second copy with all cell interiors painted white. Neither depends on the lifetime of the borrowed render. The visible PDF keeps the original page.
5. Read the second copy first with automatic page segmentation for outside text.
6. Analyze each cleaned cell, skip empty regions and recognize the others once. Use the full image and a recognition rectangle so coordinates remain page-relative.

### Cell layout

`analyze_cell` in `src/ocr/cell_layout.cpp` inspects grayscale or RGB pixels without calling OCR. It ignores thin edge traces and measures the remaining ink, not the size of the cell alone. The upper median component height sets the scale for gaps. Horizontal projection estimates line count. Vertical projection groups overlapping parts such as a dot and stem; a component is not necessarily a character.

- A compact isolated glyph or a short horizontal dash selects `PSM_SINGLE_CHAR`.
- Closely spaced groups of varying heights select `PSM_SINGLE_WORD`. Larger gaps or a run of similar heights select `PSM_SINGLE_LINE` to avoid forcing tightly spaced values into one word.
- Multiple lines, tiny ambiguous marks and wide connected shapes keep `PSM_SINGLE_BLOCK` with the full cell. A rotated mark may still look like an upright character. The classifier does not rotate text.

For a confident layout the rectangle includes available white space, clipped to the cell. It does not rescale pixels. Tesseract already includes the rectangle offset in word coordinates. The PDF renderer uses `PSM_SINGLE_LINE` for all single-line layouts: word mode can produce invalid PDF text matrices for offset rectangles. The in-memory paths do not use that renderer. `PSM_RAW_LINE` is not used: the comparison did not show a distinct advantage over word mode for isolated values. The mode alone does not trigger a retry.

### Fast cell preparation

In `auto` mode, [page processing](../src/pipeline/page_processing.cpp) uses the selected export grid. It clips cell interiors to the page and erases borders on both aligned images **before** checking native words. Fixed geometry uses cleaned grayscale for the ink check. Adaptive geometry uses the cleaned binary page so gray paper does not count as ink.

For a native reading to pass, each box must contain ink, lie at least 90% inside the cell and overlap previously covered boxes by no more than half its clipped area. Empty or oversized boxes and replacement characters fail. Together the boxes must cover at least 95% of the ink. A detached horizontal mark just left of the text can force OCR even below the 5% missing-ink limit: it could be a minus sign. These checks cannot detect a wrong digit inside a plausible box.

[Cell coverage](12_quality.md#cell-coverage-c-only) also checks the word strings and looks for smaller boxes hidden under larger ones. Accepted words and confirmed blanks bypass OCR. A table with only these cells needs no column profiles. For other cells the worker clears any rejected words and prepares a writable region of the binary page:

- If it looks blank, `recover_text` checks the aligned grayscale crop. It rejects dark debris and nearly uniform crops. On bright paper it tries a cutoff of 224 when that reveals ink; otherwise it tries a local mean threshold. The ink must have a minimum size, clear the edges and not look like a tall divider. Failed recovery skips the cell. Successful recovery marks it pale, not necessarily readable.
- For a nonblank adaptive cell, `prepare_text` uses the local mean minus 12. The odd window is based on half the shorter dimension, capped at about one fifth of an inch. The cell is marked pale if its grayscale crop has no pixel below 180. A nonblank fixed cell keeps the cleaned first-pass image.

These operations do not change the grayscale retry source or the grid. A region with no usable layout needs no OCR call. For pale regions, each candidate needs Tesseract mean text confidence of at least 80 to supply words.

### Selective cell retries

Only `recognize_cells` retries cells. The fast pipeline supplies the cleaned binary page and the aligned grayscale source with the same border mask. The single-image overloads reuse that image for retries. Passing an empty `gray` to the two-image API disables retries. Accepted native PDF words bypass OCR. Standalone PDF assembly and `recognize_image` still use one pass per region.

The first pass uses the detected layout. A retry requires plausible interior ink: edge fragments, tiny isolated marks and tall vertical runs are poor evidence for horizontal OCR. Triggers include an empty reading, low mean or minimum word confidence, poor ink coverage, too few characters for the line width, suspicious punctuation and residual borders. Confidence is a ranking signal, not a probability. Without a [scan artifact crossing](#scan-artifact-retries) or [column mismatch](#logical-column-profiles), the retry order is:

1. Retry a grayscale crop with a different segmentation mode and white padding. Double the resolution for small components. Stop if the same nonempty text returns and clears the pale confidence check.
2. Otherwise try local Otsu thresholding with wider padding and the original segmentation mode. There is no parameter sweep.

Each retry clones a crop from the same grayscale source. Undo its zoom and padding and restore the crop origin to compare boxes in cell pixels. [Candidate scoring](../src/ocr/cell_quality.cpp) uses character-weighted and minimum word confidence, ink coverage and penalties for suspicious or sparse readings.

A different reading must not be shorter or doubtful. It needs at least two characters, a score of at least 70 and at least 80% ink coverage, with at most three percentage points of coverage loss. The retries must agree, or the new reading must gain at least 15 percentage points of coverage over a nonempty first reading. Agreement adds four points. The resulting score must beat the first by **more than eight** points. A tie keeps the earlier choice. These rules can miss genuine corrections.

A pale first reading below the confidence limit still supplies its literal text, length and coverage for comparison. It cannot vote or enter the output. An eligible, non-doubtful retry can confirm the same text without counting as a change. The worker clips the winning word boxes to the cell, drops empty intersections and converts the rest to page points for assignment. See [diagnostic counters](12_quality.md#measurement-report) for the distinction between changed readings and recognized pale cells.

In memory, the worker loads the cleaned page into Tesseract once, at the first usable cell. The fast path builds 32-bit RGB pixels directly from grayscale samples. Each `SetRectangle` clears the previous recognition results without reloading the page. Only after all first readings are complete can retries replace the page with individual crops. The batch guard clears the engine's page state and restores the caller's segmentation mode on return or exception.

### Scan artifact retries

In automatic extraction the worker looks for narrow gray bands on the original render. It estimates the paper brightness before rotation and border erasure. If an OCR cell intersects a possible band, the worker [corrects a copy](../src/image/scan_correction.cpp) of its aligned, border-cleaned grayscale pixels. It uses the selected rotation to look up the original profile. It keeps the binary layout and ink for scoring. Accepted PDF text and blank cells never enter this retry path.

[Crossing evidence](../src/ocr/artifact_retry.cpp) requires an interior, glyph-sized component with ink near pixels that actually changed. A stripe across a margin, a gap between lines or blank paper does not suffice. The first word boxes may miss a damaged character, so the check uses local strokes even for a confident first reading.

A crossing takes precedence over column and doubt triggers. The two retries use the full first rectangle and the same padding, zoom and segmentation, first on grayscale and then on corrected grayscale. A multiline block stays a block. Even if the first two texts match, the third attempt still runs. Pale cells keep the confidence gate on every attempt. The two retries do not vote in column profiles.

The alternatives must come from distinct inputs, agree on the text and pass the quality checks. Both need a score of at least 85 and at least 85% ink coverage, with at most three percentage points of loss. They may change one letter or number in one word. Both OCR symbol boxes for the changed character must overlap the affected strokes. The changed word needs confidence of at least 80 in both retries. Signs, punctuation, other words and line positions must survive. Unlike an ordinary retry, this agreement does not require an eight-point score gain. The better scoring retry supplies all the words and boxes. A tie favors grayscale. If all texts match, the first reading stays unless it failed the pale gate. Unresolved conflicts keep the first reading, even if it cannot be exported. This conservative policy can miss real errors, and agreement is not proof of correctness.

### Logical column profiles

Each page has a separate [profile](../src/ocr/column_profile.cpp) per table and validated `CellRange::column`, not per position in a JSON row. `CellRegion` borrows the profile and optional crop output for the duration of the call; keep their storage stable. Cells without a range or spanning multiple rows or columns do not participate. Accepted PDF text can vote but never enters OCR. Single-line, non-doubtful first readings with a score of at least 85 can also vote. The pipeline collects all first readings before freezing the votes. Later rows can therefore inform an earlier row. Retries never vote. It ignores blank values, standalone dashes, first-row text headers, multiline strings and strings over 128 bytes.

A column needs at least two votes. The internal classes are Integer, Decimal, Currency, Percentage, Date, Identifier, Measurement, Text, Mixed and Unknown. Integer and decimal votes can coexist in a decimal column. Other conflicts produce Mixed. These are syntax hints, not calendar validation or a schema. Leading-zero digit strings count as possible identifiers. Space normalization, including nonbreaking spaces, applies only to the classification key.

Text, Mixed and Unknown do not trigger contextual retries. For a lower-scoring single line with visible ink, a mismatch can trigger a retry if one ambiguous glyph among digits could explain it. This policy uses single-line segmentation on gray and then Otsu pixels, within the same two-retry budget. Early confirmation of the original text leaves it unchanged. No character whitelist is set: it could suppress a currency sign or a legitimate code letter. The normal score and coverage checks still apply. Both readings must agree, score at least 85 and pass the doubt checks. Only the ambiguous glyph can differ from the original, and the alternative must fit the column. The pipeline exports actual OCR words, never the syntax probe. This deliberately misses some errors, including plausible but incorrect digits.

### Border profiles

`border_erase_mask` selects rule pixels near cell edges and builds a separate erasure mask with a provisional margin (two pixels at 300 DPI). It reads, but never edits, the source grayscale or the repaired geometry mask. This remains the fallback at contour gaps and junctions. At confirmed edges, the cleaner measures local stroke width across the rule. It retracts the margin for dark strokes with little support along the edge and extends it for sustained strips of ink. The search stops at a near-white gap, a second dark stroke after a light interval, or a limit derived from width and DPI. Light antialiasing close to the rule needs less support. There is no flood fill or character blacklist.

The fast path applies the same mask to the aligned grayscale and binary pages. It releases the geometry and erasure masks before recognition. Standalone OCR also follows both sides of long segments outside the cells, including slanted rules and their endpoints. It excludes cell interiors from this extra pass. Neither path changes the geometry used for table reconstruction.

A parallel stroke that touches a border for a long distance can be indistinguishable from a wider rule. Conversely, a detached stripe inside a cell is not enough evidence to erase it, even if OCR reads it as `|`.

### Local distance transform experiment

This historical comparison is not a benchmark of the current build.

The cleaner does **not** use a distance transform. We tested the [distance field idea](https://habr.com/ru/articles/215905/) on narrow strips around confirmed borders. For an ideal straight axis-aligned stroke, a peak distance `r` to the nearest background pixel gives a width of `2r - 1` for one central pixel or `2r` for two adjacent peaks. The latter center lies halfway between pixels. Near breaks, the nearest background may be along the rule rather than across it.

The prototype used exact L2 distances, rejected clipped or oversized runs and peaks inconsistent with the transverse ink span, and capped each extension at the local median. The control used the same wider search and median without checking peaks. Neither changed the shared detector.

The stress test supplied a one-pixel border and widened 100 rows inward to 1–20 pixels, with a three-row break. It reused the same raster at 150, 300 and 600 DPI. Each cell contained `12345`. The error below counts missed pixels from the known inner edge over 5,820 intact profiles. It does not penalize overshoot or measure detector accuracy. None of the three variants erased any digit pixels.

| Cleaner | Mean shortfall (px) | Rule pixels left / 130,470 | Exact OCR / 60 | 600 mask calls (ms) |
| --- | ---: | ---: | ---: | ---: |
| Current | 7.10 | 41,322 | 12 | 46 |
| Wider search with distance check | 2.45 | 14,262 | 29 | 509 |
| Wider search alone | 0 | 0 | 60 | 184 |

Times are medians of three runs, excluding OCR. On one local PDF with two workers, the distance check and wider search together produced byte-identical JSON to the current cleaner (133.05 vs 128.78 seconds; sampled peak RSS 778,600 vs 767,568 KiB). One run per variant cannot establish a timing trend or OCR accuracy. The distance check cost more and missed more ink than the wider search alone. The narrow synthetic case does not establish that a wider search is safe for real text touching borders.

## In-memory API

```cpp
std::vector<parsing::tables_to_json::Word> recognize_image(
    const cv::Mat& bgr, tesseract::TessBaseAPI& ocr, int image_dpi = 300);
```

This function is declared in [cell_recognition.h](../src/ocr/cell_recognition.h) in `parsing::text_layer_pdf`. The caller initializes `ocr` before calling and must not share it concurrently. Input must be a nonempty two-dimensional `CV_8UC3` BGR image with positive DPI. The input is not modified and no files or subprocesses are created.

Each word includes UTF-8 text and a box measured in PDF points from the top left (`72 / image_dpi` points per pixel). Text outside cells comes first, then cell text. Use the boxes to find each word’s position, not the order of the words.

The page guard in [tesseract_utils.h](../src/ocr/tesseract_utils.h) clears recognition state and restores the original segmentation mode even if recognition throws. You can reuse the engine. Pass the same image and DPI to `tables_to_json::extract_tables` along with the words.

## PDF assembly

The file-oriented path creates text-only region PDFs with Tesseract. `merge_regions` combines them pairwise through `qpdf`, carrying an unpaired layer forward when necessary. Balanced merging keeps form nesting logarithmic in region count, rather than building a deeply nested chain that readers may truncate.

Per-page layers are assembled in page order and overlaid on the source PDF. Visible source content remains, including ruled lines; the cleanup image is not substituted. Blank pages are preserved. Temporary file cleanup is best effort on return or exception. The tool publishes the final PDF only after assembly succeeds.

The tool adds a layer without removing existing text. On a searchable PDF, this can duplicate text. Don’t use it if a digital signature must stay valid: it rewrites the PDF.

## Limitations and errors

- Broken/nonrectangular grids, strong skew, and borderless layouts may fall back to outside-region OCR without reliable cell separation.
- Short line remnants can remain outside confirmed boundaries. Cleanup can also erase nearby character strokes.
- Per-cell OCR and PDF overlays cost time and temporary disk space on dense pages; fast mode avoids overlay files but still performs region recognition.
- Recognition depends on image quality, languages, and model version. Successful execution is not an accuracy guarantee.
- Page dimensions/appearance are retained by overlaying the source, but word placement is limited by rasterization and recognition accuracy.
- Missing models, unavailable/failing `qpdf`, invalid/locked PDFs, output conflicts, and OCR/write failures cause errors.

## Tests

[`tests/integration/test_pdf_add_text_layer.cpp`](../tests/integration/test_pdf_add_text_layer.cpp) uses generated grids and text to check ordinary/merged cells, outside text, bounding coordinates, blank pages, visible-image preservation, and overwrite prevention. It also checks balanced merging, line-fringe cleanup, short-boundary selection, and preservation of legitimate nearby strokes.

The same tests cover lazy worker initialization, reuse after a failed retry and column votes from later rows. With the [Docker build image](10_contributing.md#build-and-test):

```sh
docker run --rm --network none pdf-tools:dev-build ctest --test-dir /build -R '^pdf_add_text_layer\.' --output-on-failure
```

These are behavioral and geometric checks, not a benchmark tied to the contents of a particular PDF.
