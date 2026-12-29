# Removing borders without erasing text

**English** · [Русский](../../ru/development/experiments/borders.md)

[OCR guide](../algorithms.md#border-profiles) · [Quality guide](../quality.md)

This historical comparison is not a benchmark of the current build.

The cleaner does **not** use a distance transform. We tested the [distance field idea](https://habr.com/ru/articles/215905/) on narrow strips around confirmed borders. For an ideal straight axis-aligned stroke, a peak distance `r` to the nearest background pixel gives a width of `2r - 1` for one central pixel or `2r` for two adjacent peaks. The latter center lies halfway between pixels. Near breaks, the nearest background may be along the rule rather than across it.

The prototype used exact L2 distances, rejected clipped or oversized runs and peaks inconsistent with the transverse ink span, and capped each extension at the local median. The control used the same wider search and median without checking peaks. Neither changed the shared detector.

The stress test supplied a one-pixel border and widened 100 rows inward to 1–20 pixels, with a three-row break. It reused the same raster at 150, 300 and 600 DPI. Each cell contained `12345`. The error below counts missed pixels from the known inner edge over 5,820 intact profiles. It does not penalize overshoot or measure detector accuracy. None of the three variants erased any digit pixels.

| Cleaner | Mean shortfall (px) | Rule pixels left / 130,470 | Exact OCR / 60 | 600 mask calls (ms) |
| --- | ---: | ---: | ---: | ---: |
| Current | 7.10 | 41,322 | 12 | 46 |
| Wider search with distance check | 2.45 | 14,262 | 29 | 509 |
| Wider search alone | 0 | 0 | 60 | 184 |

Times are medians of three runs, excluding OCR. On one local PDF with two workers, the distance check and wider search together produced byte-identical JSON to the current cleaner (133.05 vs 128.78 seconds; sampled peak RSS 778,600 vs 767,568 KiB). One run per variant cannot establish a timing trend or OCR accuracy. The distance check cost more and missed more ink than the wider search alone. The narrow synthetic case does not establish that a wider search is safe for real text touching borders.
