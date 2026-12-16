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

Fast mode always uses the default threshold before removing noise and straightening pages.

## Errors and tests

Invalid thresholds, unreadable/invalid/locked PDFs, rendering or writing failures, and occupied output paths fail rather than replacing an existing result. Completed file output is published without overwrite; the source remains unchanged.

[`tests/unit/test_contrast.cpp`](../tests/unit/test_contrast.cpp) and [`tests/integration/test_pdf_enhance_contrast.cpp`](../tests/integration/test_pdf_enhance_contrast.cpp) cover threshold boundaries, color-to-gray behavior, pale/dark regions, PDF page preservation, and path/output validation. Run after building:

```sh
ctest --test-dir build -R '^pdf_enhance_contrast\.' --output-on-failure
```
