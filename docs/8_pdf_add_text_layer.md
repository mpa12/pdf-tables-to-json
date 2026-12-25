# Region OCR and searchable text layers

[Start here](0_start_here.md) · [Architecture](2_architecture.md) · [Table export](9_pdf_extract_tables_from_text_layer.md)

OCR reads each cell separately and also reads text outside cells. It can return words and their positions from an image in memory or add an invisible text layer to a PDF.

## CLI and file API

```sh
./build/bin/pdf_add_text_layer input.pdf
# Alternative language selection in a fresh workspace:
./build/bin/pdf_add_text_layer input.pdf eng
```

Use a relative input path. Both examples write to `output/text_layer_docs/input.pdf`. Choose one example or use separate working directories. The tool never overwrites an existing file.

Install the Tesseract models for the languages you select. The default is `rus+eng`. To read English alone, pass `eng`.

In protocol mode, set `options.languages` to one or more identifiers separated by `+`. Each identifier must contain at least one character. Use only ASCII letters, digits, and underscores.

Header: [`src/ocr/pdf_add_text_layer.h`](../src/ocr/pdf_add_text_layer.h).

`parsing::text_layer_pdf::process_pdf(input, languages = "rus+eng")` performs file-oriented OCR. It requires `qpdf` on PATH to assemble the invisible layers. The fast `pdf_extract_tables` pipeline uses `recognize_cells` with `rus+eng` on the repaired export grid. It skips outside text and cells with usable PDF words. The steps below describe standalone OCR and `recognize_image`.

## Region discovery and cleanup

1. Render at 300 DPI and detect rules with the shared 2% length policy.
2. Apply the same [local rule repairs](9_pdf_extract_tables_from_text_layer.md#local-rule-repair) and scratch removal as export before finding closed, approximately axis-aligned rectangular interior regions. Missing internal rules can produce merged cells; text spacing does not invent separators.
3. Reuse the detected segments and cell contours. For outside OCR, select long rules by their projection (at least 10% of the page dimension) from the same detection pass. This subset can differ from a separate 10% detection pass because the detector also resolves overlapping segments.
4. Clean a copy of the page using the border profiles described below. Keep the original page for the visible PDF.
5. Cover cells in another copy and recognize the outside region using automatic page segmentation.
6. Analyze each cleaned cell, skip empty regions and recognize the others once. Use the full image and a recognition rectangle so coordinates remain page-relative.

### Cell layout

`analyze_cell` in `src/ocr/cell_layout.cpp` inspects grayscale or RGB pixels without calling OCR. It ignores thin edge traces and measures the remaining ink, not the size of the cell alone. The upper median component height sets the scale for gaps. Horizontal projection estimates line count. Vertical projection groups overlapping parts such as a dot and stem; a component is not necessarily a character.

- A compact isolated glyph or a short horizontal dash selects `PSM_SINGLE_CHAR`.
- Closely spaced groups of varying heights select `PSM_SINGLE_WORD`. Larger gaps or a run of similar heights select `PSM_SINGLE_LINE` to avoid forcing tightly spaced values into one word.
- Multiple lines, tiny ambiguous marks and wide connected shapes keep `PSM_SINGLE_BLOCK` with the full cell. A rotated mark may still look like an upright character. The classifier does not rotate text.

For a confident layout the rectangle includes available white space, clipped to the cell. It does not rescale pixels. Tesseract already includes the rectangle offset in word coordinates. The PDF renderer uses `PSM_SINGLE_LINE` for all single-line layouts: word mode can produce invalid PDF text matrices for offset rectangles. The in-memory paths do not use that renderer. `PSM_RAW_LINE` is not used: the comparison did not show a distinct advantage over word mode for isolated values. The mode alone does not trigger a retry.

### Fast cell preparation

On pages selected by the local mean method, the fast pipeline checks native word coverage against the cleaned binary image rather than counting gray paper as ink. For nonempty cells that need OCR, it uses the local mean minus 12. The odd window is based on half the shorter cell dimension, capped at about one fifth of an inch.

If a cell looks empty, the pipeline checks the original grayscale crop. It rejects dark debris and nearly uniform crops. On bright paper it retains the existing cutoff of 224 when that reveals ink. Otherwise it tries the cell window. The ink must have a minimum size and clear the edges. This recovery does not change the selected grid or the grayscale retry source.

### Selective cell retries

Only `recognize_cells` retries cells. The fast pipeline supplies the cleaned binary page and the aligned grayscale source with the same border mask. Callers with only one cleaned image reuse it for both inputs. Accepted native PDF words bypass OCR. Standalone PDF assembly and `recognize_image` still use one pass per region.

The first pass uses the existing layout. A retry requires plausible interior ink: edge fragments, tiny isolated marks and tall vertical runs are poor evidence for horizontal OCR. Triggers include an empty reading, low mean or minimum word confidence, poor ink coverage, too few characters for the line width, suspicious punctuation and residual borders. Confidence is a ranking signal, not a probability.

1. Retry a grayscale crop with a different segmentation mode and white padding. Double the resolution for small components. Stop if the same nonempty text returns.
2. Otherwise try local Otsu thresholding with wider padding and the original segmentation mode. There is no parameter sweep.

Map each box back to cell pixels before comparing candidates. The score combines character-weighted and minimum word confidence with the fraction of ink covered by word boxes. Reject shorter readings, appreciable coverage loss and doubtful alternatives. A replacement must beat the first score by a margin and have either agreement between retries or a clear coverage gain over a nonempty reading. A retry cannot replace the original with a single character. These conservative checks can miss genuine corrections. For pale cells, keep the first reading for length and coverage checks even when its mean confidence is below 80. Such a reading cannot vote, confirm a retry or enter the output. A confident retry may confirm the same text. Only the winning words enter export; no character substitutions are applied.

The in-memory path loads the cleaned page into Tesseract once, at the first usable cell. It builds the same 32-bit RGB pixels directly from grayscale samples. Each `SetRectangle` clears the previous recognition results without reloading the page. Only after all first readings are complete can retries replace the page with individual crops. The batch guard clears the engine's page state and restores the caller's segmentation mode on return or exception.

### Logical column profiles

The fast pipeline groups cells by table and validated `CellRange::column`, not by position in a JSON row. Cells without a range or spanning multiple rows or columns do not participate. Accepted PDF text can vote but never enters OCR. Single-line, non-doubtful first readings with a score of at least 85 can also vote. The pipeline freezes these votes before retries. It ignores blank values, standalone dashes, first-row text headers, multiline strings and strings over 128 bytes.

A column needs at least two votes. The internal classes are Integer, Decimal, Currency, Percentage, Date, Identifier, Measurement, Text, Mixed and Unknown. Integer and decimal votes can coexist in a decimal column. Other conflicts produce Mixed. These are syntax hints, not calendar validation or a schema. Leading-zero digit strings count as possible identifiers. Space normalization, including nonbreaking spaces, applies only to the classification key.

Text, Mixed and Unknown do not trigger contextual retries. For a lower-scoring single line with visible ink, a mismatch can trigger a retry if one ambiguous glyph among digits could explain it. Both retries use single-line segmentation, one on gray and one on Otsu pixels, within the same two-retry budget. No character whitelist is set: it could suppress a currency sign or a legitimate code letter. The normal score and coverage checks still apply. Both readings must agree, score at least 85 and pass the doubt checks. Only the ambiguous glyph can differ from the original, and the alternative must fit the column. The pipeline exports actual OCR words, never the syntax probe. This deliberately misses some errors, including plausible but incorrect digits.

### Border profiles

Both paths start with a provisional margin around selected rule pixels (two pixels at 300 DPI). This remains the fallback at contour gaps and junctions. At confirmed edges, the cleaner measures local stroke width across the rule. It retracts the margin for dark strokes with little support along the edge and extends it for sustained strips of ink. The search stops at a near-white gap, a second dark stroke after a light interval, or a limit derived from width and DPI. Light antialiasing close to the rule needs less support. There is no flood fill or character blacklist.

The fast path uses the repaired grid and applies the same mask to the grayscale and denoised OCR copies. Standalone OCR also follows both sides of long segments outside the cells, including slanted rules and their endpoints. It excludes cell interiors from this extra pass. Neither path changes the geometry used for table reconstruction.

A parallel stroke that touches a border for a long distance can be indistinguishable from a wider rule. Conversely, a detached stripe inside a cell is not enough evidence to erase it, even if OCR reads it as `|`.

### Local distance transform experiment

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

This function is in `parsing::text_layer_pdf`. The caller initializes `ocr` before calling and must not share it concurrently. Input must be a nonempty two-dimensional `CV_8UC3` BGR image with positive DPI. The input is not modified and no files or subprocesses are created.

Each word includes UTF-8 text and a box measured in PDF points from the top left (`72 / image_dpi` points per pixel). Text outside cells comes first, then cell text. Use the boxes to find each word’s position, not the order of the words.

The function clears recognition state and restores the original segmentation mode. You can reuse the engine. Pass the same image and DPI to `tables_to_json::extract_tables` along with the words.

## PDF assembly

The file-oriented path creates text-only region PDFs with Tesseract. `merge_regions` combines them pairwise through `qpdf`, carrying an unpaired layer forward when necessary. Balanced merging keeps form nesting logarithmic in region count, rather than building a deeply nested chain that readers may truncate.

Per-page layers are assembled in page order and overlaid on the source PDF. Visible source content remains, including ruled lines; the cleanup image is not substituted. Blank pages are preserved. Temporary assembly files are removed during normal success or exception unwinding, and the final PDF is published only after assembly succeeds.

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

```sh
ctest --test-dir build -R '^pdf_add_text_layer\.' --output-on-failure
```

These are behavioral and geometric checks, not a benchmark tied to the contents of a particular PDF.
