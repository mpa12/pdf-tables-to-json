# Region OCR and searchable text layers

[Start here](0_start_here.md) · [Architecture](2_architecture.md) · [Table export](9_table_export.md)

The OCR module supports two outputs: word boxes directly from an in-memory image, or an invisible text layer over a PDF. Both recognize table cells separately and also process text outside cells.

## CLI and file API

```sh
./build/bin/text_layer_pdf input.pdf
# Alternative language selection in a fresh workspace:
./build/bin/text_layer_pdf input.pdf eng
```

The optional language string defaults to `rus+eng`; requested Tesseract models must be installed. Output is `output/text_layer_docs/input.pdf`. Input must be relative, and existing output is not overwritten. Protocol mode exposes `options.languages`; its identifiers must be nonempty ASCII letters/digits/underscores joined with `+`.

Header: [`src/ocr/text_layer_pdf.h`](../src/ocr/text_layer_pdf.h).

`parsing::text_layer_pdf::process_pdf(input, languages = "rus+eng")` performs file-oriented OCR. It requires `qpdf` on PATH to assemble the invisible layers. The fast `process_pdf` pipeline uses the image API instead and fixes its language selection to `rus+eng`.

## Region discovery and cleanup

1. Render at 300 DPI and detect rules with the shared 2% length policy.
2. Find closed, approximately axis-aligned rectangular interior regions. Missing internal rules can produce merged cells; text spacing does not invent separators.
3. Build an erasure mask from long rules (10% policy) and short rules restricted to an 8-pixel boundary band around confirmed cells.
4. Dilate this selected mask with a 5×5 kernel, then paint it white in an OCR-only copy. This removes a bounded two-pixel fringe without expanding through arbitrary connected text.
5. Cover cells in another copy and recognize the outside region using automatic page segmentation.
6. Recognize each cell as a single text block, using the full image and a recognition rectangle so coordinates remain page-relative.

The original page image is not cleaned in the final PDF. Cleanup is geometric, not a blacklist of characters: legitimate vertical bars are not globally discarded. Characters touching rules or their erasure margin can nevertheless be damaged.

## In-memory API

```cpp
std::vector<parsing::tables_to_json::Word> recognize_image(
    const cv::Mat& bgr, tesseract::TessBaseAPI& ocr, int image_dpi = 300);
```

This function is in `parsing::text_layer_pdf`. The caller initializes `ocr` before calling and must not share it concurrently. Input must be a nonempty two-dimensional `CV_8UC3` BGR image with positive DPI. The input is not modified and no files or subprocesses are created.

Words have UTF-8 text and bounding coordinates in PDF points with a top-left origin (`72 / image_dpi` points per pixel). Outside text is returned first, then cell text; use boxes rather than vector order to determine layout. Recognition state is cleared and the original segmentation mode is restored, allowing the initialized engine to be reused. Pair the returned words with the same image and DPI when calling `tables_to_json::extract_tables`.

## PDF assembly

The file-oriented path creates text-only region PDFs with Tesseract. `merge_regions` combines them pairwise through `qpdf`, carrying an unpaired layer forward when necessary. Balanced merging keeps form nesting logarithmic in region count, rather than building a deeply nested chain that readers may truncate.

Per-page layers are assembled in page order and overlaid on the source PDF. Visible source content remains, including ruled lines; the cleanup image is not substituted. Blank pages are preserved. Temporary assembly files are removed during normal success or exception unwinding, and the final PDF is published only after assembly succeeds.

This overlay path does not strip an existing text layer: applying it to an already searchable PDF may duplicate text. It rewrites the PDF and must not be used to preserve digital signature validity.

## Limitations and errors

- Broken/nonrectangular grids, strong skew, and borderless layouts may fall back to outside-region OCR without reliable cell separation.
- Short line remnants can remain outside confirmed boundaries. Cleanup can also erase nearby character strokes.
- Per-cell OCR and PDF overlays cost time and temporary disk space on dense pages; fast mode avoids overlay files but still performs region recognition.
- Recognition depends on image quality, languages, and model version. Successful execution is not an accuracy guarantee.
- Page dimensions/appearance are retained by overlaying the source, but word placement is limited by rasterization and recognition accuracy.
- Missing models, unavailable/failing `qpdf`, invalid/locked PDFs, output conflicts, and OCR/write failures cause errors.

## Tests

[`tests/integration/test_text_layer_pdf.cpp`](../tests/integration/test_text_layer_pdf.cpp) uses generated grids and text to check ordinary/merged cells, outside text, bounding coordinates, blank pages, visible-image preservation, and overwrite prevention. It also checks balanced merging, line-fringe cleanup, short-boundary selection, and preservation of legitimate nearby strokes.

```sh
ctest --test-dir build -R '^text_layer_pdf$' --output-on-failure
```

These are behavioral and geometric checks, not a benchmark tied to the contents of a particular PDF.
