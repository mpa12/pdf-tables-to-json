# Connected-component denoising

[Start here](0_start_here.md) · [Build and CLI conventions](1_build_and_usage.md)

`pdf_denoise` removes small, isolated specks by painting them white. It leaves other pixels alone. Use it for documents with light backgrounds, not photos.

## Usage and API

```sh
./build/bin/pdf_denoise input.pdf
# Alternative with explicit settings; use a fresh output location/workspace:
./build/bin/pdf_denoise input.pdf 8 245
```

| Positional option | Range | Default | Meaning |
|---|---|---|---|
| `max_area` | 1–1000 | 4 | Maximum ordinary component area to remove, inclusive |
| `threshold` | 1–255 | 245 | Brightness below which a pixel belongs to foreground |

Count pixels at 300 DPI to measure area. Don’t use the speck’s diameter or the original scan resolution.

Use a relative input path. The tool writes `output/denoise_docs/input.pdf` and never overwrites it. In [protocol mode](3_cli_json_protocol.md), the options are `maxArea` and `threshold`.

Header: [`src/pdf/pdf_denoise.h`](../src/pdf/pdf_denoise.h).

- `parsing::denoise_pdf::process_pdf(input, max_area = 4, threshold = 245)` writes the raster PDF.
- `remove_noise(image, max_area = 4, threshold = 245)` returns a cleaned copy and leaves the input unchanged.
- `remove_noise_in_place` uses the same component rules on a writable grayscale or BGR buffer. The fast pipeline owns the thresholded buffer and does not need a copy.
- `validate_options(max_area, threshold)` checks the same bounds used by the transform.

## Algorithm

1. Render each page in BGR at 300 DPI and calculate grayscale brightness.
2. Mark pixels below the threshold as foreground. The threshold determines membership, not output color.
3. Label components using eight-way connectivity, including diagonal contact.
4. Remove components whose area is no greater than `max_area`.
5. Apply an additional enclosed-cavity heuristic: isolated foreground islands inside small holes can be removed up to 64 pixels, provided they occupy no more than 15% of the enclosing hole area and the hole is no larger than 80×80 pixels.
6. Paint selected components white in a copy of the original color image. All other pixels remain unchanged.

The cavity rule ignores the usual area setting. It checks shapes, not letters. It does not apply the stricter threshold to an entire large table cell.

## Limitations

A high `max_area` can erase punctuation, accents and small characters. The tool keeps specks attached to text or lines because it sees them as part of the same shape. Gray or colored backgrounds can also join shapes and make white patches visible.

The output keeps all pages in order. Rasterization rounds page dimensions and removes searchable text, vector objects, and interactive features.

In `pdf_extract_tables`, denoising runs after contrast thresholding. If you run `pdf_denoise` on the original color PDF, it sees different pixels and may remove different marks.

## Errors and tests

Invalid option values, invalid input PDFs, processing failures, and output conflicts are reported as failures. Source files are not changed, and final output is published without overwrite.

[`tests/unit/test_denoise.cpp`](../tests/unit/test_denoise.cpp) and [`tests/integration/test_pdf_denoise.cpp`](../tests/integration/test_pdf_denoise.cpp) cover component-area boundaries, diagonal connectivity, enclosed islands, color preservation, blank pages, validation, and PDF output behavior using generated inputs.

```sh
ctest --test-dir build -R '^pdf_denoise\.' --output-on-failure
```
