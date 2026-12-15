# Contrast thresholding

[Start here](0_start_here.md) · [Build and CLI conventions](1_build_and_usage.md)

`contrast_pdf` removes pale content by global brightness thresholding. It is not adaptive contrast enhancement or background estimation.

## Usage and API

```sh
./build/bin/contrast_pdf input.pdf
# Alternative invocation in a fresh workspace, with a different threshold:
./build/bin/contrast_pdf input.pdf 150
```

The optional threshold is an integer from 0 to 255, default **180**. Output is `output/contrast_docs/input.pdf`, relative to the working directory. These examples are alternatives: a second invocation cannot overwrite the first output. Input must be a relative path to an existing PDF. Protocol mode exposes the same setting as `options.threshold` and supports absolute paths/custom destinations; see [CLI protocol](3_cli_json_protocol.md).

Header: [`src/pdf/contrast_pdf.h`](../src/pdf/contrast_pdf.h).

- `parsing::contrast_pdf::process_pdf(input, threshold = 180)` writes a PDF.
- `remove_low_contrast(image, threshold)` transforms a BGR image into a single-channel binary image, without file I/O.

## Algorithm

The PDF wrapper renders each page at 300 DPI. The image function converts BGR to grayscale, then maps brightness **below** the threshold to black and brightness **at or above** it to white. A threshold of 0 therefore produces white everywhere; 255 retains only fully white pixels as white.

Lower thresholds remove more pale content, including faint text and rules. Higher thresholds retain more content and noise. Color is evaluated only through grayscale brightness. Thresholds should be chosen by inspecting both text and table borders, because lost rules affect later detection and extraction.

The output preserves page count/order, with physical dimensions derived from the raster at 300 DPI. It does not preserve the original text layer, vector objects, links, or forms as such. Photographs and gradients become binary images. The fast pipeline uses this same image transform before denoising and deskewing, with the default threshold fixed.

## Errors and tests

Invalid thresholds, unreadable/invalid/locked PDFs, rendering or writing failures, and occupied output paths fail rather than replacing an existing result. Completed file output is published without overwrite; the source remains unchanged.

[`tests/unit/test_contrast.cpp`](../tests/unit/test_contrast.cpp) and [`tests/integration/test_contrast_pdf.cpp`](../tests/integration/test_contrast_pdf.cpp) cover threshold boundaries, color-to-gray behavior, pale/dark regions, PDF page preservation, and path/output validation. Run after building:

```sh
ctest --test-dir build -R '^contrast_pdf$' --output-on-failure
```
