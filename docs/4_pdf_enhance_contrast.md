# Make faint borders visible

[Start here](0_start_here.md) · [Build and CLI conventions](1_build_and_usage.md)

If a table disappears on pale paper, first compare files 01, 02 and 03 in the [debug trace](debugging.md#trace-files). If a line is present in the grayscale image but missing from the black-and-white image, the brightness cutoff may be hiding it.

## Try a different threshold

```sh
pdf_enhance_contrast input.pdf 210
```

Open `output/contrast_docs/input.pdf`. Compare the borders **and** the smallest text with the original. To try the default, omit `210` and run in a fresh directory. This tool writes a raster PDF. It does not change the settings of `pdf_extract_tables`.

## Algorithm

At the default threshold of 180, a light gray line with brightness 200 turns white. At 210, that line turns black, but a paper shadow of the same brightness does too. Lower the threshold to remove more background, or raise it to keep more faint marks.

Pixels strictly below the threshold turn black. The range is 0–255: 0 turns everything white and 255 keeps only pure white as white.

## Fast pipeline

The standalone command and legacy debug use one threshold for the whole page. Fast extraction can also compare each area with nearby paper. This helps on uneven scans, but a local cutoff can also turn shadows into lines. The extractor compares the [resulting grids](9_pdf_extract_tables_from_text_layer.md#fast-grid-selection) rather than assuming the darker image is better.

See the [comparison on synthetic pages](experiments/grid.md#binarization-checks), [C++ header](../src/pdf/pdf_enhance_contrast.h) and [protocol option](3_cli_json_protocol.md#request) `threshold`.
