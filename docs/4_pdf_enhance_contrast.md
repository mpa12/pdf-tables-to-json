# Contrast thresholding

[Start here](0_start_here.md) · [Build and CLI conventions](1_build_and_usage.md)

`pdf_enhance_contrast` turns each page black and white. It uses one brightness threshold for the whole page, without adjusting for the background.

## Usage and API

```sh
./build/bin/pdf_enhance_contrast input.pdf
# Alternative invocation in a fresh workspace, with a different threshold:
./build/bin/pdf_enhance_contrast input.pdf 150
```

Use a relative path to an existing PDF. Choose an integer threshold from 0 to 255 (default: **180**).

Both examples write to `output/contrast_docs/input.pdf` in the working directory. To compare thresholds, run each example in a separate working directory. The tool refuses to overwrite the first result.

For absolute paths or a custom destination, use the [CLI protocol](3_cli_json_protocol.md). Set `options.threshold` to change the default threshold.

Header: [`src/pdf/pdf_enhance_contrast.h`](../src/pdf/pdf_enhance_contrast.h).

- `parsing::contrast_pdf::process_pdf(input, threshold = 180)` writes a PDF.
- `remove_low_contrast(image, threshold)` transforms a BGR image into a single-channel binary image, without file I/O.

## Algorithm

The tool renders each page at 300 DPI and converts BGR pixels to grayscale. Pixels **below** the threshold turn black. All others turn white. At 0, the whole page turns white. At 255, only pure white stays white.

A lower threshold removes more noise but can erase faint text and borders. A higher threshold keeps more detail and noise. Check both the text and the borders. Missing lines can prevent the tools from finding tables or cells.

The output keeps all pages in order. The 300 DPI images determine the page sizes. Photos and gradients become black and white. Text layers, vector objects, links and forms no longer work as PDF elements.

## Fast pipeline

Fast extraction and its default debug trace can switch methods. The standalone command and `pdf_extract_tables_debug --legacy` use the fixed threshold.

The fast pipeline starts at 180. It samples the upper quartile of brightness in quarter-inch tiles, compares the 5th and 95th percentiles of those estimates and counts dark samples. A sustained horizontal stroke must be darker than the paper on both sides by at least 16 levels. On clean paper the stroke must also be too pale for the fixed threshold. On dark or uneven paper with substantial dark coverage, darker strokes can also trigger a second pass.

That pass uses the local mean minus 14. Its odd window spans at least one eighth of an inch or twelve estimated stroke widths, whichever is larger. The local pass wins if its largest connected group has at least two reconstructed cells and more cells than the fixed result. For equal groups of two or more cells, [structural evidence](7_pdf_filter_table_pages.md#structural-evidence-in-the-fast-pipeline) can break the tie. All other ties keep the fixed result. This rejects isolated pale frames but can miss a genuine single-cell table, a steeply tilted rule or a faint vertical divider without horizontal evidence. More closed cells do not guarantee a better transcription.

## Errors and tests

Invalid thresholds, unreadable/invalid/locked PDFs, rendering or writing failures, and occupied output paths fail rather than replacing an existing result. Completed file output is published without overwrite; the source remains unchanged.

[`tests/unit/test_contrast.cpp`](../tests/unit/test_contrast.cpp) and [`tests/integration/test_pdf_enhance_contrast.cpp`](../tests/integration/test_pdf_enhance_contrast.cpp) cover threshold boundaries, color-to-gray behavior, pale/dark regions, PDF page preservation, and path/output validation. Run after building:

```sh
ctest --test-dir build -R '^pdf_enhance_contrast\.' --output-on-failure
```
