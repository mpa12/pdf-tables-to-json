# Deskewing and line visualization

[Start here](0_start_here.md) · [Architecture](2_architecture.md) · [Build guide](1_build_and_usage.md)

`rotate_pdf` corrects overall page skew using long ruled strokes. `red_lines_pdf` visualizes shared detector geometry; it does not deskew or remove lines.

## Usage and API

```sh
./build/bin/rotate_pdf input.pdf
./build/bin/red_lines_pdf input.pdf
```

Outputs are respectively `output/rotated_docs/input.pdf` and `output/red_lines/input.pdf`. Each command accepts one relative input path and has no positional tuning options. Existing results are not overwritten. Use [protocol mode](3_cli_json_protocol.md) for absolute paths, isolated workspaces, and custom destinations.

Headers:

- [`src/pdf/rotate_pdf.h`](../src/pdf/rotate_pdf.h): `parsing::rotate_pdf::find_alignment(image)` returns an optional `Alignment` with an angle; `rotate_image(image, angle)` returns the rotated image; `process_pdf(input)` handles PDF I/O.
- [`src/pdf/red_lines_pdf.h`](../src/pdf/red_lines_pdf.h): `parsing::red_lines_pdf::highlight_lines(image)` returns a highlighted image; `process_pdf(input)` writes a PDF.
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

The PDF wrapper skips rotation when the absolute correction is at most 0.001°. Otherwise, an affine rotation with cubic interpolation expands the canvas to retain corners and fills exposed regions white. Positive applied angles are counterclockwise. Pages with no usable vote are retained without rotation.

## Red-line diagnostics

`red_lines_pdf` draws detector centerlines in red using their average thickness and the same 10% length policy. It does not expand the drawing to include all neighboring ink. Antialiased edges may remain visible, and short separators may not be highlighted.

The result is a diagnostic for **long-line geometry**, not a complete table-cell mask: OCR and table export use a shorter 2% threshold. Deskewing additionally refits source strokes, so the visualization is not a drawing of its final vote set.

## Limitations and output behavior

Both wrappers write raster PDFs at 300 DPI. Page order/count are retained, but text layers, vector content, and interactive features are not retained as such. Unrotated/unmarked pages are still rasterized. Deskewing increases page dimensions when the canvas expands; otherwise physical dimensions follow pixel rounding.

This corrects a single overall skew, not perspective, curved pages, or 90°/180° text orientation. Long decorative edges and conflicting slopes can bias the chosen group. Pale, broken, curved, or noisy strokes may not qualify. There is no guaranteed angle when the source has no suitable rules.

Invalid or password-requiring PDFs, output conflicts, and rendering/writing failures are errors. Source files are unchanged. Large pages require several raster buffers even when processing sequentially.

## Tests

[`tests/unit/test_line_detection.cpp`](../tests/unit/test_line_detection.cpp) covers length-policy boundaries, centerlines/thickness, slanted geometry, and neighboring-stroke separation. [`tests/unit/test_alignment.cpp`](../tests/unit/test_alignment.cpp) and [`tests/integration/test_rotate_pdf.cpp`](../tests/integration/test_rotate_pdf.cpp) cover skew signs, group selection, blank/short-line cases, expanded white margins, and PDF output behavior. [`tests/integration/test_red_lines_pdf.cpp`](../tests/integration/test_red_lines_pdf.cpp) exercises visualization independently.

```sh
ctest --test-dir build -R '^(line_detection|rotate_pdf|red_lines_pdf)$' --output-on-failure
```
