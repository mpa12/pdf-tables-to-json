# Connected-component denoising

[Start here](0_start_here.md) · [Build and CLI conventions](1_build_and_usage.md)

`denoise_pdf` paints small isolated foreground components white while preserving other pixels. It targets specks on light document backgrounds, not photographic noise.

## Usage and API

```sh
./build/bin/denoise_pdf input.pdf
# Alternative with explicit settings; use a fresh output location/workspace:
./build/bin/denoise_pdf input.pdf 8 245
```

| Positional option | Range | Default | Meaning |
|---|---|---|---|
| `max_area` | 1–1000 | 4 | Maximum ordinary component area to remove, inclusive |
| `threshold` | 1–255 | 245 | Brightness below which a pixel belongs to foreground |

Areas are pixel counts after rendering at 300 DPI, not diameters or source-scan units. Output is `output/denoise_docs/input.pdf`. Input is relative; existing output is not replaced. [Protocol mode](3_cli_json_protocol.md) calls the options `maxArea` and `threshold`.

Header: [`src/pdf/denoise_pdf.h`](../src/pdf/denoise_pdf.h).

- `parsing::denoise_pdf::process_pdf(input, max_area = 4, threshold = 245)` writes the raster PDF.
- `remove_noise(image, max_area = 4, threshold = 245)` returns a cleaned BGR copy.
- `validate_options(max_area, threshold)` checks the same bounds used by the transform.

## Algorithm

1. Render each page in BGR at 300 DPI and calculate grayscale brightness.
2. Mark pixels below the threshold as foreground. The threshold determines membership, not output color.
3. Label components using eight-way connectivity, including diagonal contact.
4. Remove components whose area is no greater than `max_area`.
5. Apply an additional enclosed-cavity heuristic: isolated foreground islands inside small holes can be removed up to 64 pixels, provided they occupy no more than 15% of the enclosing hole area and the hole is no larger than 80×80 pixels.
6. Paint selected components white in a copy of the original color image. All other pixels remain unchanged.

The cavity rule is independent of the ordinary area setting. It is geometric, not recognition of letter shapes, and does not apply the stronger threshold to a whole large table cell.

## Limitations

The algorithm cannot distinguish punctuation, diacritics, and legitimate small marks from noise. Increasing `max_area` can erase characters. Noise connected to text or a rule remains part of that larger component; it is not separately removed. Gray/colored backgrounds can join components, and white replacement may be visible on a nonwhite background.

Page count and order are retained; page dimensions are rounded through rasterization. Original searchable text and vector/interactive PDF structure are not preserved. In the fast pipeline this step follows binary contrast thresholding; running it independently on a color PDF is a different input condition.

## Errors and tests

Invalid option values, invalid input PDFs, processing failures, and output conflicts are reported as failures. Source files are not changed, and final output is published without overwrite.

[`tests/unit/test_denoise.cpp`](../tests/unit/test_denoise.cpp) and [`tests/integration/test_denoise_pdf.cpp`](../tests/integration/test_denoise_pdf.cpp) cover component-area boundaries, diagonal connectivity, enclosed islands, color preservation, blank pages, validation, and PDF output behavior using generated inputs.

```sh
ctest --test-dir build -R '^denoise_pdf$' --output-on-failure
```
