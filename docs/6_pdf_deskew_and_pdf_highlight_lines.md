# Deskewing and line visualization

[Start here](0_start_here.md) · [Architecture](2_architecture.md) · [Build guide](1_build_and_usage.md)

`pdf_deskew` uses long lines to straighten a page. `pdf_highlight_lines` draws the detected lines in red without rotating the page or removing lines.

## Usage and API

```sh
./build/bin/pdf_deskew input.pdf
./build/bin/pdf_highlight_lines input.pdf
```

- `pdf_deskew` writes `output/rotated_docs/input.pdf`.
- `pdf_highlight_lines` writes `output/red_lines/input.pdf`.

Both commands take one relative input path and no other positional arguments. Neither overwrites files. Use [protocol mode](3_cli_json_protocol.md) for absolute paths, separate workspaces or custom destinations.

Headers:

- [`src/pdf/pdf_deskew.h`](../src/pdf/pdf_deskew.h): `parsing::rotate_pdf::find_alignment(image)` returns an optional `Alignment` with an angle; `rotate_image(image, angle)` returns the rotated image; `process_pdf(input)` handles PDF I/O.
- [`src/pdf/pdf_highlight_lines.h`](../src/pdf/pdf_highlight_lines.h): `parsing::red_lines_pdf::highlight_lines(image)` returns a highlighted image; `process_pdf(input)` writes a PDF.
- [`src/image/line_detection.h`](../src/image/line_detection.h): shared `detect`, `rasterize`, and `draw` functions.

## Skew estimation

Pages are rendered at 300 DPI. Shared line detection combines continuous axis-aligned dark runs with slanted line segments. Deskewing uses a minimum projection of **10% of page width** for predominantly horizontal strokes or **10% of page height** for predominantly vertical ones, inclusive. The predominant axis is the larger projection; this is not text-orientation detection.

Detector segments seed a separate fit to the original dark stroke:

1. Sample cross-sections along each seed, using a bounded search near its centerline.
2. Reject unusually wide samples, such as crossings, and fits without enough straight source support.
3. Merge overlapping fits with sufficiently similar slope and center into physical-line votes.
4. Select the orientation group with more votes; ties favor horizontal lines.
5. Average that group's angles with equal weight per reconstructed line, including genuinely zero-angle lines. This is neither length weighting nor a modal-angle estimator.

The implementation samples 79 positions, requires at least 40 usable samples, and rejects fits with RMS center deviation above one pixel. These are internal pixel heuristics, not CLI options. Re-estimating from source strokes allows small skew to survive the shared geometry detector's near-axis treatment.

The tool leaves the page angle unchanged if no lines qualify for a vote or if the correction is 0.001° or less in either direction.

For larger corrections, the tool rotates the page with an affine transform and cubic interpolation. Positive angles rotate the page counterclockwise. The canvas expands to keep all four corners, and the tool fills the new margins with white.

## Red-line diagnostics

`pdf_highlight_lines` draws detector centerlines in red using their average thickness and the same 10% length policy. It does not expand the drawing to include all neighboring ink. Antialiased edges may remain visible, and short separators may not be highlighted.

The red lines show **long lines**, not every cell border. OCR and export also use shorter lines (2% threshold). The rotation tool fits the lines to the original strokes again, so it may use a different set of lines.

## Limitations and output behavior

Both wrappers write raster PDFs at 300 DPI. Page order/count are retained, but text layers, vector content, and interactive features are not retained as such. Unrotated/unmarked pages are still rasterized. Deskewing increases page dimensions when the canvas expands; otherwise physical dimensions follow pixel rounding.

The tool corrects one tilt angle for the whole page. It cannot fix perspective, curved pages or text rotated by 90° or 180°. Decorative edges and lines at different angles can skew the result. If lines are too pale, broken, curved or noisy, the tool may miss them and choose an unreliable angle.

Invalid or password-requiring PDFs, output conflicts, and rendering/writing failures are errors. Source files are unchanged. Large pages require several raster buffers even when processing sequentially.

## Tests

[`tests/unit/test_line_detection.cpp`](../tests/unit/test_line_detection.cpp) covers length-policy boundaries, centerlines/thickness, slanted geometry, and neighboring-stroke separation. [`tests/unit/test_alignment.cpp`](../tests/unit/test_alignment.cpp) and [`tests/integration/test_pdf_deskew.cpp`](../tests/integration/test_pdf_deskew.cpp) cover skew signs, group selection, blank/short-line cases, expanded white margins, and PDF output behavior. [`tests/integration/test_pdf_highlight_lines.cpp`](../tests/integration/test_pdf_highlight_lines.cpp) exercises visualization independently.

```sh
ctest --test-dir build -R '^(line_detection|pdf_deskew|pdf_highlight_lines)\.' --output-on-failure
```
