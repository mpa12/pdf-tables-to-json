# Make faint borders visible

**English** · [Русский](../ru/guides/contrast.md)

[Start here](../getting-started/quickstart.md) · [CLI reference](../reference/cli.md)

If a table disappears on pale paper, first compare files 01, 02 and 03 in the [debug trace](../reference/debug-report.md#trace-files). If a line is present in the grayscale image but missing from the black-and-white image, the brightness cutoff may be hiding it.

## Try a different threshold

```sh
pdf_enhance_contrast input.pdf 210
```

Open `output/contrast_docs/input.pdf`. Compare the borders **and** the smallest text with the original. To try the default, omit `210` and run in a fresh directory. This tool writes a raster PDF. It does not change the settings of `pdf_extract_tables`.

## Choosing the threshold

At the default threshold of 180, a light gray line with brightness 200 turns white. At 210, that line turns black, but a paper shadow of the same brightness does too. Lower the threshold to remove more background, or raise it to keep more faint marks.

Pixels strictly below the threshold turn black. The range is 0–255: 0 turns everything white and 255 keeps only pure white as white.

See [how the extractor chooses a grid](../development/algorithms.md#fast-grid-selection) and the [protocol option](../reference/json-protocol.md#request) `threshold`.
