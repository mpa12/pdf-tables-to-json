# Fast pipeline performance

## Scope and method

The baseline was a copy of the working tree before the performance changes, including uncommitted alignment and column profile work. Both versions ran on the same local `documents/1.pdf` (35 pages, SHA-256 `b140adf147224c93f7d2e324c23459ef975cd2147501700d09dc249f133e7cd0`). The Docker build environment had 8 logical CPUs, Release builds, the pinned `rus+eng` models, 300 DPI, `OMP_THREAD_LIMIT=1` and one OpenCV thread per operation. Each version ran once per worker count, in sequence, in fresh CLI processes. This is a local comparison, not a throughput guarantee.

Temporary copies of the sources used steady-clock scope timers with one stderr record per event. No probes were added to the shipped code. Wall time includes process startup, work, writing stdout to a file and shutdown. Peak RSS is the child process high-water mark (`ru_maxrss` in KiB divided by 1024), not container memory. For uninstrumented comparisons, run `OMP_THREAD_LIMIT=1 pdf_extract_tables documents/1.pdf N` in each image for N = 1, 2, 4 and compare stdout with `cmp`. Use the [quality tool](12_quality.md) for per-page decisions, not CLI timings: diagnostic mode also computes structural evidence.

## Results

| Workers | Wall seconds before → after | Time saved | Peak MiB before → after | RSS saved | Speedup vs one worker, before → after |
|---:|---:|---:|---:|---:|---:|
| 1 | 314.77 → 246.31 | 21.7% | 446.5 → 374.8 | 16.1% | 1.00× → 1.00× |
| 2 | 185.96 → 139.17 | 25.2% | 709.8 → 631.3 | 11.1% | 1.69× → 1.77× |
| 4 | 141.76 → 112.93 | 20.3% | 1108.9 → 935.9 | 15.6% | 2.22× → 2.18× |

All six outputs were identical: 102,420 bytes, 56 tables, 4,656 cells, SHA-256 `733c14d3de3e4575c5650b9c32c3a1d52c81bc747bed511a55c0b98fa82f7325`. This checks stability, not transcription accuracy. Each run made 4,552 initial calls and 914 retries (5,466 total). Engine initialization counts were 1, 2 and 4, respectively.

## Stage timings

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

## Decisions and limits

- Keep the rendered page only until conversion to owned grayscale. Denoise the thresholded buffer in place and release border masks before OCR. Only active workers hold rasters; results remain ordered in memory until all workers finish.
- Keep full-page geometry: length cutoffs depend on page size and rotation changes the coordinate frame. The 10% and 2% passes cannot share final segments: filtering precedes track merging, duplicate removal and corner adjustment. Corner pairs and skew support can take quadratic time in segment count. The skew support pass is capped at 1,024 votes.
- Cell grouping uses contour parents, sorted boundaries and a sweep for overlap checks. Boundary searches can still scan many nearby starts. Structure analysis sweeps crossing spans and checks local ink. Word assignment scans all cells per word, but took under 14 ms across the document. An index would add complexity without a demonstrated bottleneck.
- Keep page coordinates for first-pass OCR. Load the page once per batch, recognize only selected rectangles and use local crops for retries. Preserve the existing empty-cell, native-text and retry decisions. The CLI limits OpenCV threading; the caller must still set the OpenMP limit before launch. More workers consume more memory even with this limit.
