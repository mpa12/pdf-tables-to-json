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

`parsing::text_layer_pdf::process_pdf(input, languages = "rus+eng")` performs file-oriented OCR. It requires `qpdf` on PATH to assemble the invisible layers. The fast `pdf_extract_tables` pipeline uses the image API instead and fixes its language selection to `rus+eng`.

## Region discovery and cleanup

1. Render at 300 DPI and detect rules with the shared 2% length policy.
2. Find closed, approximately axis-aligned rectangular interior regions. Missing internal rules can produce merged cells; text spacing does not invent separators.
3. Build an erasure mask from long rules (10% policy) and short rules restricted to an 8-pixel boundary band around confirmed cells.
4. Dilate this selected mask with a 5×5 kernel, then paint it white in an OCR-only copy. This removes a bounded two-pixel fringe without expanding through arbitrary connected text.
5. Cover cells in another copy and recognize the outside region using automatic page segmentation.
6. Recognize each cell as a single text block, using the full image and a recognition rectangle so coordinates remain page-relative.

Only the OCR copy changes. The final PDF keeps the original page image. The tool removes lines by shape, so it doesn’t discard every vertical bar. It can still damage characters on or near a line.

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
