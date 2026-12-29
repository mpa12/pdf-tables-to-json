# Performance measurements

**English** · [Русский](../../ru/development/experiments/performance.md)

[Benchmark procedure](../performance.md) · [Quality checks](../quality.md)

These runs describe the inputs and builds named in each section. They are not timing guarantees for the current release.

## Table orientation comparison

We reused the [orientation baseline](orientation.md#before-orientation-correction) at `4eca0ba`, including the same two 21-page fixtures and four local four-page samples. Both Release builds used GCC 12.2, Poppler 22.12, Tesseract 5.3, the same pinned `rus+eng` models, 300 DPI, `OMP_THREAD_LIMIT=1`, eight logical CPUs and 6 GiB with no extra swap. Input and model hashes matched. The runs were hours apart on a shared Core i5-11300H, not alternating on an isolated host. Other services were active. Small changes, particularly on inputs without probes, need not come from this code.

Each entry is the median before → after, with one warm-up and five timed ordinary CLI launches at each worker count. RSS is the median of the individual child peaks. This comparison includes all orientation work, not just diagnostics. The CLI did not write debug files.

| Input | Wall seconds, 1 worker | 2 workers | 4 workers | Peak MiB, 1 worker | 2 workers | 4 workers |
|---|---:|---:|---:|---:|---:|---:|
| Native fixture | 5.494 → 5.034 | 3.558 → 2.841 | 1.924 → 1.903 | 172.2 → 182.0 | 238.8 → 248.6 | 404.8 → 407.2 |
| Raster fixture | 24.516 → 26.424 | 13.124 → 16.316 | 8.521 → 10.668 | 246.3 → 246.5 | 308.6 → 294.7 | 513.3 → 530.0 |
| Local 1, image only | 8.639 → 13.875 | 5.544 → 9.523 | 4.048 → 6.717 | 358.5 → 360.1 | 516.7 → 517.0 | 906.1 → 895.8 |
| Local 2, image only | 1.069 → 1.090 | 0.808 → 0.804 | 0.624 → 0.644 | 104.0 → 103.8 | 168.9 → 168.0 | 231.0 → 226.6 |
| Local 3, text layer | 7.261 → 7.399 | 4.366 → 4.219 | 2.525 → 2.593 | 339.6 → 339.8 | 595.6 → 587.3 | 990.6 → 979.5 |
| Local 4, image only | 5.930 → 5.799 | 4.855 → 4.164 | 3.187 → 3.384 | 347.7 → 347.7 | 503.6 → 503.7 | 840.4 → 788.0 |

**The 15% mean scan slowdown target was missed.** For each image-only input and worker count we calculated the percentage change in median wall time, then averaged those changes equally. The raster fixture took 7.8%, 24.3% and 25.2% longer (mean 19.1% over three settings). The three image-only local samples averaged 21.4% over nine settings. Together the 12 comparisons averaged 20.8%. Using five-run means instead of medians gave 21.3%; comparing the total wall time of all 60 timed runs per build gave 24.5%. Image-only files are not proof of scanner provenance. Four workers still beat one on the raster fixture, by 2.48× after versus 2.88× before.

Separate measurements help explain the cost:

- The raster fixture needed 340 probe calls for 144 samples. The 167 cells sent to final OCR needed 4 retries instead of 74. That saves 70 calls but still leaves 511 recognition calls instead of 241. The orientation decisions alone took 12.20 s in the single-worker measurement. They are part of coverage, not an extra time to add to CLI wall time.
- Local 1 had the largest slowdown (60.6–71.8%). It added 100 probes but saved only two final attempts (164 → 162). Five sampled groups consumed 7.37 s in the single-worker measurement. One group used all four turns on five samples for a single reliable vote. Local 4 used 28 probes for four votes on nine samples. Neither group reached the five-vote minimum. Local 2 had only groups too small to probe. Local 3 made seven native decisions without probes.
- The ordinary pipeline creates rotated binary and grayscale crops only for confirmed nonzero turns. They stay alive through export; probe images are local to one cell. The inverse mapping of diagnostic boxes and copying of recovered pixels back to the page run only for an observer. The measurements show no uniform increase in peak memory. A smaller sample budget would need new checks for wrong turns and abstentions, not just faster timings.

## Release comparison with the office baseline

The baseline was `3e9769f` with the original office fixtures. This comparison includes all raster pipeline changes since then, not just grid selection. Both Release images ran the same bytes with the pinned models, 300 DPI, `OMP_THREAD_LIMIT=1`, eight logical CPUs and a 6 GiB limit on a shared Core i5-11300H host. The images took turns running first. These are medians of five ordinary CLI runs per image after one warm-up, with two requested workers. A single page uses one worker.

| Input | Wall seconds, baseline → release | Peak MiB, baseline → release | Native cells | OCR calls (retries included) | Release fallbacks / source pages |
|---|---:|---:|---:|---:|---:|
| Clean digital grids | 1.728 → 0.961 | 518.0 → 517.6 | 364 | 0 | 0/4 |
| Shaded digital page | 0.268 → 0.267 | 117.2 → 117.1 | 8 | 0 | 1/1 |
| Mixed office fixture | 1.582 → 1.582 | 219.8 → 219.7 | 11 | 15 | 5/5 |
| Local Word sample | 4.043 → 4.066 | 571.0 → 571.2 | 461 | 4 (2 retries) | 4/4 |
| Local scan | 3.317 → 3.296 | 267.8 → 267.9 | 0 | 111 (7 retries) | 1/1 |
| Text without tables | 0.238 → 0.239 | 116.9 → 116.8 | 0 | 0 | 1/1 |
| Borderless table | 0.243 → 0.241 | 116.8 → 117.0 | 0 | 0 | 1/1 |
| Two-table variations | 3.704 → 3.210 | 506.6 → 505.1 | 37 | 3 | 6/10 |
| Partial text and outlined sign | 0.389 → 0.371 | 169.0 → 158.2 | 2 | 5 (2 retries) | 3/4 |
| Hidden letter over 25 positions | 1.147 → 1.190 | 170.0 → 170.0 | 34 → 27 | 16 → 23 | 25/25 |

The baseline always used full selection. Counts come from separate measurements. A single count means both builds agreed. The shaded and text-only pages also appear in the mixed fixture. All 168 outputs were stable within each build across repeats and worker counts. Only the hidden-letter example changed between builds: seven more OCR calls corrected seven cells at a cost of 3.8% more time. See the [quality checks](office.md#release-checks).

Before the final check, the partial-text example took 7% longer than the baseline in two runs of the protocol. On short pages a letter can be tall enough to pass the line detector's length cutoff. The [early fallback](../algorithms.md#fast-grid-selection) now skips the extra detection pass in that case. The slowdown did not recur in the final paired comparison above.

**Keep the light selector enabled.** Clean grids took 44.4% less time with two workers, 47.3% less with one and 40.9% less with four. The two-table variations took 13.3% less time with two workers. No structural regression was found. The mixed fixture needed full selection throughout: its median changed by −0.6% with one worker and +2.0% with four. Neither that fixture nor the local Word and scan samples show a clear speed gain.

## Light grid comparison

These local Release measurements compare the [light grid check](../algorithms.md#fast-grid-selection) with full selection, using the same text policy. Each entry is the median of five ordinary CLI runs after a warm-up, with two requested workers, 300 DPI, `OMP_THREAD_LIMIT=1`, eight logical CPUs and a 6 GiB limit. One-page inputs use only one worker. A separate `table_quality measure` run counted full selections, including early disqualifications and rejected pages.

| Input | Full selections with the check | Wall seconds, before → after | Peak MiB, before → after |
|---|---:|---:|---:|
| Clean synthetic digital pages | 0/4 | 1.816 → 1.026 | 517.6 → 517.6 |
| Shaded digital page | 1/1 | 0.279 → 0.272 | 117.2 → 117.2 |
| Local Word sample | 4/4 | 4.405 → 4.347 | 571.3 → 571.1 |
| Local scan | 1/1 | 3.531 → 3.533 | 268.1 → 268.2 |
| Mixed office fixture | 5/5 | 1.677 → 1.697 | 219.8 → 219.6 |
| Text without tables | 1/1 | 0.251 → 0.257 | 116.8 → 117.0 |

The clean synthetic PDF had four pages of 20 rows by five columns, with black rules, small native labels and blank cells. All 400 cells matched the drawing labels. Its time fell by 46% with one worker, 43% with two and 37% with four. The shaded digital page and text-only page are also part of the mixed fixture, not independent samples. Small changes on pages that went through full selection are not evidence of a speedup. The Word and scan samples have no independent transcription.

A second comparison joined the clean pages, Word sample, scan and mixed fixture in that order. The builds alternated first place in each pair of runs. With two workers, four of 14 pages took the light path. Median wall time fell from 8.879 s to 8.094 s (8.8%); the five measured runs ranged from 8.801 to 9.008 s before and 7.945 to 8.320 s after. Median peak RSS rose from 584.3 to 585.1 MiB. All 12 outputs, including warm-ups, were byte-identical (20 tables, 1,051 cells). This supports enabling the check by default for the narrow set of pages that pass it. The gain depends on the share of clean grids. The comparison does not show faster extraction on the local Word or scan sample alone.

## Historical measurements

The measurements below are from an earlier experiment, **not** a rerun of the current benchmark procedure and not results for the current refactoring.

### Scope and method

The baseline was a copy of the working tree before the performance changes, including uncommitted alignment and column profile work. Both versions ran on the same local `documents/1.pdf` (35 pages, SHA-256 `b140adf147224c93f7d2e324c23459ef975cd2147501700d09dc249f133e7cd0`). The Docker build environment had 8 logical CPUs, Release builds, the pinned `rus+eng` models, 300 DPI, `OMP_THREAD_LIMIT=1` and one OpenCV thread per operation. Each version ran once per worker count, in sequence, in fresh CLI processes. This is a local comparison, not a throughput guarantee.

Temporary copies of the sources used steady-clock scope timers with one stderr record per event. No probes were added to the shipped code. Wall time includes process startup, work, writing stdout to a file and shutdown. Peak RSS is the child process high-water mark (`ru_maxrss` in KiB divided by 1024), not container memory. The [comparison above](../performance.md#compare-two-builds) uses no stage timers.

### Results

| Workers | Wall seconds before → after | Time saved | Peak MiB before → after | RSS saved | Speedup vs one worker, before → after |
|---:|---:|---:|---:|---:|---:|
| 1 | 314.77 → 246.31 | 21.7% | 446.5 → 374.8 | 16.1% | 1.00× → 1.00× |
| 2 | 185.96 → 139.17 | 25.2% | 709.8 → 631.3 | 11.1% | 1.69× → 1.77× |
| 4 | 141.76 → 112.93 | 20.3% | 1108.9 → 935.9 | 15.6% | 2.22× → 2.18× |

All six outputs were identical: 102,420 bytes, 56 tables, 4,656 cells, SHA-256 `733c14d3de3e4575c5650b9c32c3a1d52c81bc747bed511a55c0b98fa82f7325`. This checks stability, not transcription accuracy. Each run made 4,552 initial calls and 914 retries (5,466 total). Engine initialization counts were 1, 2 and 4, respectively.

### Stage timings

Values are accumulated elapsed seconds across workers, before → after. Do not sum columns: workers overlap, and alignment includes its own line detection. These measurements predate the change that defers PDF word extraction until a grid is found. The original render scope includes native word extraction and copying the render or converting it to grayscale under the lock, not lock wait. Binarization includes the old expansion to BGR. Geometry repair covers rule junctions and scratch removal. Cell detection includes contour processing and logical indexing. First readings include evaluation; retries include crop preparation and evaluation. Page image setup moved from per-cell loading to the first reading. Timers do not cover every operation.

| Stage | 1 worker | 2 workers | 4 workers |
|---|---:|---:|---:|
| Render and transfer | 6.692 → 6.618 | 6.926 → 6.858 | 8.366 → 8.231 |
| Binarization | 0.168 → 0.070 | 0.198 → 0.068 | 0.288 → 0.097 |
| Denoising | 2.591 → 2.066 | 2.619 → 2.374 | 3.159 → 2.829 |
| Skew estimation | 14.810 → 14.840 | 15.873 → 15.416 | 21.113 → 19.968 |
| Line detection, both passes | 30.399 → 30.415 | 32.328 → 31.489 | 43.301 → 41.545 |
| Geometry repair | 0.369 → 0.226 | 0.402 → 0.239 | 0.592 → 0.352 |
| Cell detection | 0.457 → 0.444 | 0.472 → 0.453 | 0.656 → 0.651 |
| OCR initialization | 0.101 → 0.112 | 0.225 → 0.223 | 0.606 → 0.833 |
| First OCR readings | 216.746 → 151.925 | 255.916 → 173.601 | 395.773 → 290.215 |
| OCR retries | 44.467 → 46.776 | 54.681 → 52.445 | 90.379 → 87.844 |
| Word assignment | 0.0112 → 0.0094 | 0.0113 → 0.0103 | 0.0136 → 0.0136 |
| Table assembly | 0.0036 → 0.0031 | 0.0036 → 0.0033 | 0.0042 → 0.0040 |
| JSON serialization | 0.00090 → 0.00079 | 0.00096 → 0.00077 | 0.00112 → 0.00081 |

The main saving was in first readings. Single-worker retries took 2.31 s longer; skew and line detection were also slightly slower in that run. Initialization took longer at one and four workers. Four-worker relative scaling fell slightly despite lower absolute time. One sample cannot distinguish persistent regressions from run-to-run variation.

### Decisions and limits

- Keep the rendered page only until conversion to owned grayscale. Denoise the thresholded buffer in place and release border masks before OCR. Only active workers hold rasters; results remain ordered in memory until all workers finish.
- Keep full-page geometry: length cutoffs depend on page size and rotation changes the coordinate frame. The 10% and 2% passes cannot share final segments: filtering precedes track merging, duplicate removal and corner adjustment. Corner pairs and skew support can take quadratic time in segment count. The skew support pass is capped at 1,024 votes.
- Cell grouping uses contour parents, sorted boundaries and a sweep for overlap checks. Boundary searches can still scan many nearby starts. Structure analysis sweeps crossing spans and checks local ink. Word assignment scans all cells per word, but took under 14 ms across the document. An index would add complexity without a demonstrated bottleneck.
- Keep page coordinates for first-pass OCR. Load the page once per batch, recognize only selected rectangles and use local crops for retries. Preserve the existing empty-cell, native-text and retry decisions. The CLI limits OpenCV threading; the caller must still set the OpenMP limit before launch. More workers consume more memory even with this limit.
