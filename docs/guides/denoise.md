# Remove isolated specks

**English** · [Русский](../ru/guides/denoise.md)

[Start here](../getting-started/quickstart.md) · [CLI reference](../reference/cli.md)

`pdf_denoise` removes small, isolated specks by painting them white. It leaves other pixels alone. Use it for documents with light backgrounds, not photos.

Start with `pdf_denoise input.pdf` and open `output/denoise_docs/input.pdf`. Zoom in on decimal points and accents before increasing the area limit. A setting that removes dust can also turn `12.50` into `1250`.

To try a larger area in a fresh working directory:

```sh
pdf_denoise input.pdf 8 245
```

| Positional option | Range | Default | Meaning |
|---|---|---|---|
| `max_area` | 1–1000 | 4 | Maximum ordinary component area to remove, inclusive |
| `threshold` | 1–255 | 245 | Brightness below which a pixel belongs to foreground |

Count pixels at 300 DPI to measure area. Don’t use the speck’s diameter or the original scan resolution.

## What changes

The threshold identifies foreground pixels. It does not turn the whole page black and white. The tool paints small isolated shapes white and leaves other pixels alone. A speck touching a letter, even diagonally, becomes part of that letter. Inside a small enclosed hole, a separate rule can remove an island larger than `max_area`.

The output is a raster PDF. Keep the original if you need searchable text. Fast extraction may skip denoising on clean grids. When it does denoise, it works on a black-and-white image, so the standalone color result may differ. Check 02–04 in the [trace](../reference/debug-report.md#trace-files) to see what happened during extraction.

See the [C++ header](../../src/pdf/pdf_denoise.h) and [protocol options](../reference/json-protocol.md#request) `maxArea` and `threshold`.
