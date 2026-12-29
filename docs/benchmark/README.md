# PDF table extraction benchmark

**English** · [Русский](../ru/benchmark/README.md)

5 benchmark CPU workflows · 35 synthetic PDFs · 33 tables · 405 reference cells · 2026-12-29

Local pre-release: pdf-tables-to-json 0.7.0 · commit `c6a1d7bf2098` (modified build inputs) · source SHA-256 `71d926debf46`. Other libraries: stable PyPI releases resolved before this run.

Quality: 37 dev pages. Timing: 10 of those pages (5 repetitions). Host exclusivity was not verified. OCR support varies by workflow.

## Key findings

- **All cells:** pdf-tables-to-json — 322/405 exact matches (79.5%, highest observed).
- **Numeric cells:** pdf-tables-to-json — 90/113 exact matches (79.6%, highest observed).
- **Clean → degraded scans:** pdf-tables-to-json 94.8% → 52.6%; PaddleOCR 12.4% → 8.2%.
- **Native:** pdfplumber, Camelot matched every reference cell.
- **Mixed:** pdf-tables-to-json matched every reference cell.
- **Rotated:** pdf-tables-to-json matched every reference cell.
- **Borderless:** PyMuPDF matched every reference cell.
- **Cold start:** pdfplumber recorded the shortest median (176 ms) on the CI subset.

| Library | Exact cells ↑ | Exact numbers ↑ | Cold median ↓ | Cold peak ↓ |
| --- | --- | --- | --- | --- |
| pdf-tables-to-json | 79.5% | 79.6% | 547 ms | 181.5 MiB |
| PyMuPDF | 37.5% | 35.4% | 2.78 s | 256.9 MiB |
| pdfplumber | 32.3% | 28.3% | 176 ms | 34.8 MiB |
| Camelot | 39.8% | 38.1% | 682 ms | 138.3 MiB |
| PaddleOCR | 14.8% | 7.1% | 8.22 s | 925.0 MiB |

[Accuracy](#accuracy) · [Document types](#document-types) · [Performance](#performance) · [Errors](#errors) · [Metrics](#how-to-read-the-metrics) · [Details](#detailed-results) · [Data](#data)

## Accuracy

An exact match requires the original text at the original position. A missing cell, a lost leading zero or a changed decimal separator counts as an error.

![Exact cells](charts/accuracy.svg)

![Exact numeric cells](charts/numeric-accuracy.svg)

| Library | Exact cells | Exact numbers | Row shape | Count F1 | Completion |
| --- | --- | --- | --- | --- | --- |
| pdf-tables-to-json | 322/405 | 90/113 | 72.7% | 90.9% | 100.0% |
| PyMuPDF | 152/405 | 40/113 | 36.4% | 68.0% | 100.0% |
| pdfplumber | 131/405 | 32/113 | 36.4% | 65.3% | 100.0% |
| Camelot | 161/405 | 43/113 | 33.3% | 65.3% | 100.0% |
| PaddleOCR | 60/405 | 8/113 | 24.2% | 56.5% | 100.0% |

## Document types

Integrated OCR: **pdf-tables-to-json, PaddleOCR**. Other workflows receive no external OCR. The corpus includes English and Russian. Language models and layout strategies differ.

![Exact cells by document type](charts/accuracy-by-category.svg)

| Category | Cells | pdf-tables-to-json | PyMuPDF | pdfplumber | Camelot | PaddleOCR |
| --- | --- | --- | --- | --- | --- | --- |
| Native | 103 | 99.0% | 93.2% | 100.0% | 100.0% | 26.2% |
| Scanned | 97 | 94.8% | 0.0% | 0.0% | 0.0% | 12.4% |
| Degraded | 97 | 52.6% | 0.0% | 0.0% | 0.0% | 8.2% |
| Mixed | 35 | 100.0% | 65.7% | 77.1% | 77.1% | 37.1% |
| Rotated | 42 | 100.0% | 4.8% | 2.4% | 73.8% | 0.0% |
| Borderless | 31 | 0.0% | 100.0% | 0.0% | 0.0% | 0.0% |

Pages without tables have no reference cells. See false alarms under [Errors](#errors).

## Performance

The CI subset is not additional quality evidence. Each container had a 1-core CPU quota, 2048 MiB of memory and a 120 s deadline. Each mode uses only pages where every participating workflow succeeded on every repetition. Failures include excluded pages. N/A means unavailable, not zero.

### Cold start

Each request starts a process and loads the library and models. Container startup is excluded.

![Cold latency](charts/cold-latency.svg)

| Library | Pages | Samples | Median | p95 | CPU median | Peak | Failures |
| --- | --- | --- | --- | --- | --- | --- | --- |
| pdf-tables-to-json | 10/10 | 50 | 547 ms | 2.36 s | 545 ms | 181.5 MiB | 0 |
| PyMuPDF | 10/10 | 50 | 2.78 s | 4.16 s | 2.77 s | 256.9 MiB | 0 |
| pdfplumber | 10/10 | 50 | 176 ms | 228 ms | 176 ms | 34.8 MiB | 0 |
| Camelot | 10/10 | 50 | 682 ms | 889 ms | 670 ms | 138.3 MiB | 0 |
| PaddleOCR | 10/10 | 50 | 8.22 s | 10.87 s | 8.21 s | 925.0 MiB | 0 |

### Warm processing

The second request reopens a PDF in an initialized worker. Warm-ups are excluded from latency.

![Warm latency](charts/warm-latency.svg)

| Library | Pages | Samples | Median | p95 | CPU median | Peak | Failures |
| --- | --- | --- | --- | --- | --- | --- | --- |
| PyMuPDF | 10/10 | 50 | 1.05 s | 2.19 s | 1.04 s | 336.2 MiB | 0 |
| pdfplumber | 10/10 | 50 | 7.03 ms | 16.4 ms | 6.33 ms | 34.8 MiB | 0 |
| Camelot | 10/10 | 50 | 97.9 ms | 131 ms | 97.1 ms | 141.3 MiB | 0 |
| PaddleOCR | 10/10 | 50 | 2.91 s | 6.18 s | 2.91 s | 954.5 MiB | 0 |

pdf-tables-to-json: N/A — no persistent public worker.

### Peak memory

The container high-water mark includes subprocesses. Warm peaks include initialization.

![Cold peak memory](charts/memory.svg)

### Accuracy and speed

Each dot combines two separate measurements, not a single score. See the [summary table](#key-findings) for exact values at the displayed precision.

![Dev accuracy and CI cold latency](charts/accuracy-vs-speed.svg)

## Errors

Wrong means a paired position with different text. Missing cells do not contribute to character error rate (CER). A low CER can hide low coverage. Alarms count pages with predictions among pages without reference tables.

| Library | Wrong | Missing | Extra | CER ↓ | Coverage ↑ | Alarms ↓ |
| --- | --- | --- | --- | --- | --- | --- |
| pdf-tables-to-json | 33 | 50 | 41 | 10.3% | 87.7% | 2/6 |
| PyMuPDF | 38 | 215 | 16 | 14.5% | 46.9% | 0/6 |
| pdfplumber | 36 | 238 | 13 | 19.1% | 41.2% | 0/6 |
| Camelot | 16 | 228 | 12 | 6.5% | 43.7% | 0/6 |
| PaddleOCR | 60 | 285 | 14 | 48.5% | 29.6% | 0/6 |

## Dataset and methodology

synthetic-v1 uses labels created before PDF rendering. No real documents or held-out results are included. Results describe these workflows on this sample, not general performance on arbitrary PDFs. The benchmark does not repair predictions.

| Library | Version | Integrated OCR |
| --- | --- | --- |
| pdf-tables-to-json | 0.7.0 | Tesseract 5.3.0 rus+eng |
| PyMuPDF | 2.3 | No |
| pdfplumber | 0.11.11 | No |
| Camelot | 2.3.0 | No |
| PaddleOCR | 3.8.0 | PP-OCRv5 en |

## How to read the metrics

↑ Higher is better. ↓ Lower is better. N/A also covers zero denominators.

<details>
<summary>Definitions, formulas and examples</summary>

↑ Higher is better. ↓ Lower is better. Totals use summed counts, not averages of page percentages. For example, 10/10 and 45/90 exact cells give 55/100 (55%), not 75%.

### Table counts and content

On each page, TP is the smaller of the reference and predicted table counts. FP counts extra tables and FN counts missing ones. Count agreement is not localization: one wrong table in place of one expected table still earns one count hit.

| Metric | How to read it |
| --- | --- |
| Precision ↑ | TP / (TP + FP). What fraction of predictions fit the expected count? |
| Recall ↑ | TP / (TP + FN). What fraction of expected tables did the count cover? |
| Count F1 ↑ | 2 × TP / (2 × TP + FP + FN). Penalizes both extra and missing tables. |
| Row shape ↑ | Reference tables with the correct row count and cell count in every row / all reference tables. Does not verify text or merged cells. |
| Cell exact ↑ | Exact strings at the expected positions / all reference cells, including empty and missing cells. |
| Numeric exact ↑ | Exact strings / all numeric reference cells. Signs, leading zeros, space grouping and decimal commas or points matter. Dates, percentages and currency symbols are excluded. |
| Paired coverage ↑ | Reference cells with a prediction at the same position / all reference cells. Wrong values still count as paired. |
| CER ↓ | Character error rate: insertions, deletions and substitutions / reference characters in paired cells only. Can exceed 100%. |

Tables pair by reading order on the same page, then rows and cells by position. A missing column can shift later values. Case, spaces and line breaks must match. Read CER with paired coverage: skipping a difficult table can leave CER low while reducing Cell exact.

### Omissions, false alarms and failures

| Metric | How to read it |
| --- | --- |
| Missing / extra rows and cells ↓ | Positions absent from the prediction or added beyond the reference. A missing or extra table contributes its rows and cells once. |
| Lost values ↓ | Nonempty reference cells that were omitted or returned empty. This can overlap with missing cells. |
| Filled blanks ↓ | Empty reference cells that received nonempty text. |
| Alarm / negative pages ↓ | Pages with a false alarm / pages with no reference tables. Negative FP counts individual tables on those pages. |
| Rejected / failed negatives | Rejected means a successful empty result on a negative page. A failed request never counts as a correct rejection. |
| Completion ↑ | Successful requests (ok) / scheduled requests. A valid empty result counts as success, not necessarily correct extraction. |

Other outcomes: **error** (execution failed), **timeout** (deadline exceeded), **invalid_output** (invalid response or output limit) and **unsupported** (workflow unavailable). On positive pages these outcomes count as missing tables and cells.

### Geometry

Intersection over union (IoU) is the overlap area divided by the combined area of two boxes. Boxes match one-to-one without using text: IoU ≥ 0.50 for tables and ≥ 0.80 for cells inside matched tables. Geometry uses the same precision, recall and F1 formulas, but TP counts matched boxes. Eligible pages have the required coordinates; conditioning tables are the matched tables used for cell scoring. Compare only identical eligible page sets. Missing coordinates are not zero accuracy.

### Timing and resources

Quality comes from the separate dev run. CI timings do not change its scores. Warm-ups are excluded from timing distributions.

| Metric | How to read it |
| --- | --- |
| Cold / warm | Cold starts a new process including model loading, not container startup. Warm measures the next request in an initialized worker. Both include extraction and output conversion. |
| Pages / total | Common pages / selected pages. Common requires every participating workflow to succeed on every repetition of that mode. Excluded pages are the remainder. |
| Samples (n) | Number of available measurements. Successful includes all successes for one workflow; common restricts those to shared pages. Empty results can be successful. |
| Median / p95 ↓ | Typical elapsed time and the nearest-rank 95th percentile: at least 95% of samples finish within p95. Maximum is the largest observation. |
| CPU median ↓ | Median CPU time consumed by the process tree, including child processes, not elapsed time. |
| Peak ↓ | Maximum container memory high-water mark, including initialization and any warm-up. Not memory added by one warm request. |
| Failures ↓ | Unsuccessful measured attempts across all pages. Timeouts exceeded the deadline; OOM indicates an out-of-memory kill. oomUnknown means insufficient evidence. |
| Disagreements ↓ | Page and workflow combinations with changing status or normalized output across repetitions, counted separately per mode. |

Summary times are milliseconds and memory is MiB. Detailed wallNs and cpuNs are nanoseconds; peakBytes is in bytes. Compare common pages only, alongside quality and exclusions. Never compare smoke timings, single participants or different tracks.

</details>

## Detailed results

All is the subtotal. Geometry is descriptive: compare only identical eligible page sets.

<details>
<summary>pdf-tables-to-json 0.7.0 — counts, content, failures and geometry</summary>

### Count proxy and recovery

| Category | TP | FP (extra) | FN (missing) | Precision | Recall | F1 |
| --- | --- | --- | --- | --- | --- | --- |
| all | 30 | 3 | 3 | 30/33 (90.91%) | 30/33 (90.91%) | 60/66 (90.91%) |
| borderless | 0 | 0 | 3 | 0/0 (N/A) | 0/3 (0.00%) | 0/3 (0.00%) |
| degraded | 7 | 1 | 0 | 7/8 (87.50%) | 7/7 (100.00%) | 14/15 (93.33%) |
| mixed | 3 | 0 | 0 | 3/3 (100.00%) | 3/3 (100.00%) | 6/6 (100.00%) |
| native | 9 | 0 | 0 | 9/9 (100.00%) | 9/9 (100.00%) | 18/18 (100.00%) |
| negative | 0 | 2 | 0 | 0/2 (0.00%) | 0/0 (N/A) | 0/2 (0.00%) |
| rotated | 4 | 0 | 0 | 4/4 (100.00%) | 4/4 (100.00%) | 8/8 (100.00%) |
| scanned | 7 | 0 | 0 | 7/7 (100.00%) | 7/7 (100.00%) | 14/14 (100.00%) |

| Category | Row shape | Cell exact | Numeric exact | CER | Paired coverage | Completion |
| --- | --- | --- | --- | --- | --- | --- |
| all | 24/33 (72.73%) | 322/405 (79.51%) | 90/113 (79.65%) | 167/1629 (10.25%) | 355/405 (87.65%) | 37/37 (100.00%) |
| borderless | 0/3 (0.00%) | 0/31 (0.00%) | 0/11 (0.00%) | 0/0 (N/A) | 0/31 (0.00%) | 3/3 (100.00%) |
| degraded | 1/7 (14.29%) | 51/97 (52.58%) | 15/27 (55.56%) | 153/369 (41.46%) | 78/97 (80.41%) | 7/7 (100.00%) |
| mixed | 3/3 (100.00%) | 35/35 (100.00%) | 13/13 (100.00%) | 0/135 (0.00%) | 35/35 (100.00%) | 3/3 (100.00%) |
| native | 9/9 (100.00%) | 102/103 (99.03%) | 24/24 (100.00%) | 3/518 (0.58%) | 103/103 (100.00%) | 9/9 (100.00%) |
| negative | 0/0 (N/A) | 0/0 (N/A) | 0/0 (N/A) | 0/0 (N/A) | 0/0 (N/A) | 4/4 (100.00%) |
| rotated | 4/4 (100.00%) | 42/42 (100.00%) | 11/11 (100.00%) | 0/151 (0.00%) | 42/42 (100.00%) | 4/4 (100.00%) |
| scanned | 7/7 (100.00%) | 92/97 (94.85%) | 27/27 (100.00%) | 11/456 (2.41%) | 97/97 (100.00%) | 7/7 (100.00%) |

| Category | Missing rows | Extra rows | Missing cells | Extra cells | Lost values | Filled blanks |
| --- | --- | --- | --- | --- | --- | --- |
| all | 12 | 27 | 50 | 41 | 55 | 0 |
| borderless | 12 | 0 | 31 | 0 | 30 | 0 |
| degraded | 0 | 25 | 19 | 39 | 25 | 0 |
| mixed | 0 | 0 | 0 | 0 | 0 | 0 |
| native | 0 | 0 | 0 | 0 | 0 | 0 |
| negative | 0 | 2 | 0 | 2 | 0 | 0 |
| rotated | 0 | 0 | 0 | 0 | 0 | 0 |
| scanned | 0 | 0 | 0 | 0 | 0 | 0 |

| Category | Scheduled | ok | error | timeout | invalid\_output | unsupported | Negative pages | Alarm pages | Negative FP | Rejected | Failed negatives |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| all | 37 | 37 | 0 | 0 | 0 | 0 | 6 | 2 | 2 | 4 | 0 |
| borderless | 3 | 3 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| degraded | 7 | 7 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| mixed | 3 | 3 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| native | 9 | 9 | 0 | 0 | 0 | 0 | 2 | 0 | 0 | 2 | 0 |
| negative | 4 | 4 | 0 | 0 | 0 | 0 | 4 | 2 | 2 | 2 | 0 |
| rotated | 4 | 4 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| scanned | 7 | 7 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |

### Geometry (descriptive only)

| Category | Level | Eligible pages | Conditioning tables | Precision | Recall | F1 |
| --- | --- | --- | --- | --- | --- | --- |
| all | table | 0/37 (0.00%) | N/A | 0/0 (N/A) | 0/0 (N/A) | 0/0 (N/A) |
| all | cell | 0/37 (0.00%) | 0 | 0/0 (N/A) | 0/0 (N/A) | 0/0 (N/A) |
| borderless | table | 0/3 (0.00%) | N/A | 0/0 (N/A) | 0/0 (N/A) | 0/0 (N/A) |
| borderless | cell | 0/3 (0.00%) | 0 | 0/0 (N/A) | 0/0 (N/A) | 0/0 (N/A) |
| degraded | table | 0/7 (0.00%) | N/A | 0/0 (N/A) | 0/0 (N/A) | 0/0 (N/A) |
| degraded | cell | 0/7 (0.00%) | 0 | 0/0 (N/A) | 0/0 (N/A) | 0/0 (N/A) |
| mixed | table | 0/3 (0.00%) | N/A | 0/0 (N/A) | 0/0 (N/A) | 0/0 (N/A) |
| mixed | cell | 0/3 (0.00%) | 0 | 0/0 (N/A) | 0/0 (N/A) | 0/0 (N/A) |
| native | table | 0/9 (0.00%) | N/A | 0/0 (N/A) | 0/0 (N/A) | 0/0 (N/A) |
| native | cell | 0/9 (0.00%) | 0 | 0/0 (N/A) | 0/0 (N/A) | 0/0 (N/A) |
| negative | table | 0/4 (0.00%) | N/A | 0/0 (N/A) | 0/0 (N/A) | 0/0 (N/A) |
| negative | cell | 0/4 (0.00%) | 0 | 0/0 (N/A) | 0/0 (N/A) | 0/0 (N/A) |
| rotated | table | 0/4 (0.00%) | N/A | 0/0 (N/A) | 0/0 (N/A) | 0/0 (N/A) |
| rotated | cell | 0/4 (0.00%) | 0 | 0/0 (N/A) | 0/0 (N/A) | 0/0 (N/A) |
| scanned | table | 0/7 (0.00%) | N/A | 0/0 (N/A) | 0/0 (N/A) | 0/0 (N/A) |
| scanned | cell | 0/7 (0.00%) | 0 | 0/0 (N/A) | 0/0 (N/A) | 0/0 (N/A) |

</details>

<details>
<summary>PyMuPDF 2.3 — counts, content, failures and geometry</summary>

### Count proxy and recovery

| Category | TP | FP (extra) | FN (missing) | Precision | Recall | F1 |
| --- | --- | --- | --- | --- | --- | --- |
| all | 17 | 0 | 16 | 17/17 (100.00%) | 17/33 (51.52%) | 34/50 (68.00%) |
| borderless | 3 | 0 | 0 | 3/3 (100.00%) | 3/3 (100.00%) | 6/6 (100.00%) |
| degraded | 0 | 0 | 7 | 0/0 (N/A) | 0/7 (0.00%) | 0/7 (0.00%) |
| mixed | 3 | 0 | 0 | 3/3 (100.00%) | 3/3 (100.00%) | 6/6 (100.00%) |
| native | 8 | 0 | 1 | 8/8 (100.00%) | 8/9 (88.89%) | 16/17 (94.12%) |
| negative | 0 | 0 | 0 | 0/0 (N/A) | 0/0 (N/A) | 0/0 (N/A) |
| rotated | 3 | 0 | 1 | 3/3 (100.00%) | 3/4 (75.00%) | 6/7 (85.71%) |
| scanned | 0 | 0 | 7 | 0/0 (N/A) | 0/7 (0.00%) | 0/7 (0.00%) |

| Category | Row shape | Cell exact | Numeric exact | CER | Paired coverage | Completion |
| --- | --- | --- | --- | --- | --- | --- |
| all | 12/33 (36.36%) | 152/405 (37.53%) | 40/113 (35.40%) | 126/868 (14.52%) | 190/405 (46.91%) | 37/37 (100.00%) |
| borderless | 3/3 (100.00%) | 31/31 (100.00%) | 11/11 (100.00%) | 0/156 (0.00%) | 31/31 (100.00%) | 3/3 (100.00%) |
| degraded | 0/7 (0.00%) | 0/97 (0.00%) | 0/27 (0.00%) | 0/0 (N/A) | 0/97 (0.00%) | 7/7 (100.00%) |
| mixed | 2/3 (66.67%) | 23/35 (65.71%) | 6/13 (46.15%) | 42/135 (31.11%) | 35/35 (100.00%) | 3/3 (100.00%) |
| native | 7/9 (77.78%) | 96/103 (93.20%) | 23/24 (95.83%) | 8/496 (1.61%) | 99/103 (96.12%) | 9/9 (100.00%) |
| negative | 0/0 (N/A) | 0/0 (N/A) | 0/0 (N/A) | 0/0 (N/A) | 0/0 (N/A) | 4/4 (100.00%) |
| rotated | 0/4 (0.00%) | 2/42 (4.76%) | 0/11 (0.00%) | 76/81 (93.83%) | 25/42 (59.52%) | 4/4 (100.00%) |
| scanned | 0/7 (0.00%) | 0/97 (0.00%) | 0/27 (0.00%) | 0/0 (N/A) | 0/97 (0.00%) | 7/7 (100.00%) |

| Category | Missing rows | Extra rows | Missing cells | Extra cells | Lost values | Filled blanks |
| --- | --- | --- | --- | --- | --- | --- |
| all | 69 | 2 | 215 | 16 | 226 | 0 |
| borderless | 0 | 0 | 0 | 0 | 0 | 0 |
| degraded | 31 | 0 | 97 | 0 | 95 | 0 |
| mixed | 0 | 0 | 0 | 4 | 12 | 0 |
| native | 2 | 0 | 4 | 3 | 7 | 0 |
| negative | 0 | 0 | 0 | 0 | 0 | 0 |
| rotated | 5 | 2 | 17 | 9 | 17 | 0 |
| scanned | 31 | 0 | 97 | 0 | 95 | 0 |

| Category | Scheduled | ok | error | timeout | invalid\_output | unsupported | Negative pages | Alarm pages | Negative FP | Rejected | Failed negatives |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| all | 37 | 37 | 0 | 0 | 0 | 0 | 6 | 0 | 0 | 6 | 0 |
| borderless | 3 | 3 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| degraded | 7 | 7 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| mixed | 3 | 3 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| native | 9 | 9 | 0 | 0 | 0 | 0 | 2 | 0 | 0 | 2 | 0 |
| negative | 4 | 4 | 0 | 0 | 0 | 0 | 4 | 0 | 0 | 4 | 0 |
| rotated | 4 | 4 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| scanned | 7 | 7 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |

### Geometry (descriptive only)

| Category | Level | Eligible pages | Conditioning tables | Precision | Recall | F1 |
| --- | --- | --- | --- | --- | --- | --- |
| all | table | 36/37 (97.30%) | N/A | 15/16 (93.75%) | 15/32 (46.88%) | 30/48 (62.50%) |
| all | cell | 14/37 (37.84%) | 15 | 131/182 (71.98%) | 131/179 (73.18%) | 262/361 (72.58%) |
| borderless | table | 3/3 (100.00%) | N/A | 3/3 (100.00%) | 3/3 (100.00%) | 6/6 (100.00%) |
| borderless | cell | 3/3 (100.00%) | 3 | 1/31 (3.23%) | 1/31 (3.23%) | 2/62 (3.23%) |
| degraded | table | 7/7 (100.00%) | N/A | 0/0 (N/A) | 0/7 (0.00%) | 0/7 (0.00%) |
| degraded | cell | 0/7 (0.00%) | 0 | 0/0 (N/A) | 0/0 (N/A) | 0/0 (N/A) |
| mixed | table | 3/3 (100.00%) | N/A | 2/3 (66.67%) | 2/3 (66.67%) | 4/6 (66.67%) |
| mixed | cell | 2/3 (66.67%) | 2 | 18/25 (72.00%) | 18/25 (72.00%) | 36/50 (72.00%) |
| native | table | 9/9 (100.00%) | N/A | 8/8 (100.00%) | 8/9 (88.89%) | 16/17 (94.12%) |
| native | cell | 7/9 (77.78%) | 8 | 88/102 (86.27%) | 88/99 (88.89%) | 176/201 (87.56%) |
| negative | table | 4/4 (100.00%) | N/A | 0/0 (N/A) | 0/0 (N/A) | 0/0 (N/A) |
| negative | cell | 0/4 (0.00%) | 0 | 0/0 (N/A) | 0/0 (N/A) | 0/0 (N/A) |
| rotated | table | 3/4 (75.00%) | N/A | 2/2 (100.00%) | 2/3 (66.67%) | 4/5 (80.00%) |
| rotated | cell | 2/4 (50.00%) | 2 | 24/24 (100.00%) | 24/24 (100.00%) | 48/48 (100.00%) |
| scanned | table | 7/7 (100.00%) | N/A | 0/0 (N/A) | 0/7 (0.00%) | 0/7 (0.00%) |
| scanned | cell | 0/7 (0.00%) | 0 | 0/0 (N/A) | 0/0 (N/A) | 0/0 (N/A) |

</details>

<details>
<summary>pdfplumber 0.11.11 — counts, content, failures and geometry</summary>

### Count proxy and recovery

| Category | TP | FP (extra) | FN (missing) | Precision | Recall | F1 |
| --- | --- | --- | --- | --- | --- | --- |
| all | 16 | 0 | 17 | 16/16 (100.00%) | 16/33 (48.48%) | 32/49 (65.31%) |
| borderless | 0 | 0 | 3 | 0/0 (N/A) | 0/3 (0.00%) | 0/3 (0.00%) |
| degraded | 0 | 0 | 7 | 0/0 (N/A) | 0/7 (0.00%) | 0/7 (0.00%) |
| mixed | 3 | 0 | 0 | 3/3 (100.00%) | 3/3 (100.00%) | 6/6 (100.00%) |
| native | 9 | 0 | 0 | 9/9 (100.00%) | 9/9 (100.00%) | 18/18 (100.00%) |
| negative | 0 | 0 | 0 | 0/0 (N/A) | 0/0 (N/A) | 0/0 (N/A) |
| rotated | 4 | 0 | 0 | 4/4 (100.00%) | 4/4 (100.00%) | 8/8 (100.00%) |
| scanned | 0 | 0 | 7 | 0/0 (N/A) | 0/7 (0.00%) | 0/7 (0.00%) |

| Category | Row shape | Cell exact | Numeric exact | CER | Paired coverage | Completion |
| --- | --- | --- | --- | --- | --- | --- |
| all | 12/33 (36.36%) | 131/405 (32.35%) | 32/113 (28.32%) | 145/758 (19.13%) | 167/405 (41.23%) | 37/37 (100.00%) |
| borderless | 0/3 (0.00%) | 0/31 (0.00%) | 0/11 (0.00%) | 0/0 (N/A) | 0/31 (0.00%) | 3/3 (100.00%) |
| degraded | 0/7 (0.00%) | 0/97 (0.00%) | 0/27 (0.00%) | 0/0 (N/A) | 0/97 (0.00%) | 7/7 (100.00%) |
| mixed | 3/3 (100.00%) | 27/35 (77.14%) | 8/13 (61.54%) | 25/135 (18.52%) | 35/35 (100.00%) | 3/3 (100.00%) |
| native | 9/9 (100.00%) | 103/103 (100.00%) | 24/24 (100.00%) | 0/518 (0.00%) | 103/103 (100.00%) | 9/9 (100.00%) |
| negative | 0/0 (N/A) | 0/0 (N/A) | 0/0 (N/A) | 0/0 (N/A) | 0/0 (N/A) | 4/4 (100.00%) |
| rotated | 0/4 (0.00%) | 1/42 (2.38%) | 0/11 (0.00%) | 120/105 (114.29%) | 29/42 (69.05%) | 4/4 (100.00%) |
| scanned | 0/7 (0.00%) | 0/97 (0.00%) | 0/27 (0.00%) | 0/0 (N/A) | 0/97 (0.00%) | 7/7 (100.00%) |

| Category | Missing rows | Extra rows | Missing cells | Extra cells | Lost values | Filled blanks |
| --- | --- | --- | --- | --- | --- | --- |
| all | 77 | 2 | 238 | 13 | 241 | 0 |
| borderless | 12 | 0 | 31 | 0 | 30 | 0 |
| degraded | 31 | 0 | 97 | 0 | 95 | 0 |
| mixed | 0 | 0 | 0 | 0 | 8 | 0 |
| native | 0 | 0 | 0 | 0 | 0 | 0 |
| negative | 0 | 0 | 0 | 0 | 0 | 0 |
| rotated | 3 | 2 | 13 | 13 | 13 | 0 |
| scanned | 31 | 0 | 97 | 0 | 95 | 0 |

| Category | Scheduled | ok | error | timeout | invalid\_output | unsupported | Negative pages | Alarm pages | Negative FP | Rejected | Failed negatives |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| all | 37 | 37 | 0 | 0 | 0 | 0 | 6 | 0 | 0 | 6 | 0 |
| borderless | 3 | 3 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| degraded | 7 | 7 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| mixed | 3 | 3 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| native | 9 | 9 | 0 | 0 | 0 | 0 | 2 | 0 | 0 | 2 | 0 |
| negative | 4 | 4 | 0 | 0 | 0 | 0 | 4 | 0 | 0 | 4 | 0 |
| rotated | 4 | 4 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| scanned | 7 | 7 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |

### Geometry (descriptive only)

| Category | Level | Eligible pages | Conditioning tables | Precision | Recall | F1 |
| --- | --- | --- | --- | --- | --- | --- |
| all | table | 35/37 (94.59%) | N/A | 14/14 (100.00%) | 14/31 (45.16%) | 28/45 (62.22%) |
| all | cell | 12/37 (32.43%) | 14 | 162/162 (100.00%) | 162/162 (100.00%) | 324/324 (100.00%) |
| borderless | table | 3/3 (100.00%) | N/A | 0/0 (N/A) | 0/3 (0.00%) | 0/3 (0.00%) |
| borderless | cell | 0/3 (0.00%) | 0 | 0/0 (N/A) | 0/0 (N/A) | 0/0 (N/A) |
| degraded | table | 7/7 (100.00%) | N/A | 0/0 (N/A) | 0/7 (0.00%) | 0/7 (0.00%) |
| degraded | cell | 0/7 (0.00%) | 0 | 0/0 (N/A) | 0/0 (N/A) | 0/0 (N/A) |
| mixed | table | 3/3 (100.00%) | N/A | 3/3 (100.00%) | 3/3 (100.00%) | 6/6 (100.00%) |
| mixed | cell | 3/3 (100.00%) | 3 | 35/35 (100.00%) | 35/35 (100.00%) | 70/70 (100.00%) |
| native | table | 9/9 (100.00%) | N/A | 9/9 (100.00%) | 9/9 (100.00%) | 18/18 (100.00%) |
| native | cell | 7/9 (77.78%) | 9 | 103/103 (100.00%) | 103/103 (100.00%) | 206/206 (100.00%) |
| negative | table | 4/4 (100.00%) | N/A | 0/0 (N/A) | 0/0 (N/A) | 0/0 (N/A) |
| negative | cell | 0/4 (0.00%) | 0 | 0/0 (N/A) | 0/0 (N/A) | 0/0 (N/A) |
| rotated | table | 2/4 (50.00%) | N/A | 2/2 (100.00%) | 2/2 (100.00%) | 4/4 (100.00%) |
| rotated | cell | 2/4 (50.00%) | 2 | 24/24 (100.00%) | 24/24 (100.00%) | 48/48 (100.00%) |
| scanned | table | 7/7 (100.00%) | N/A | 0/0 (N/A) | 0/7 (0.00%) | 0/7 (0.00%) |
| scanned | cell | 0/7 (0.00%) | 0 | 0/0 (N/A) | 0/0 (N/A) | 0/0 (N/A) |

</details>

<details>
<summary>Camelot 2.3.0 — counts, content, failures and geometry</summary>

### Count proxy and recovery

| Category | TP | FP (extra) | FN (missing) | Precision | Recall | F1 |
| --- | --- | --- | --- | --- | --- | --- |
| all | 16 | 0 | 17 | 16/16 (100.00%) | 16/33 (48.48%) | 32/49 (65.31%) |
| borderless | 0 | 0 | 3 | 0/0 (N/A) | 0/3 (0.00%) | 0/3 (0.00%) |
| degraded | 0 | 0 | 7 | 0/0 (N/A) | 0/7 (0.00%) | 0/7 (0.00%) |
| mixed | 3 | 0 | 0 | 3/3 (100.00%) | 3/3 (100.00%) | 6/6 (100.00%) |
| native | 9 | 0 | 0 | 9/9 (100.00%) | 9/9 (100.00%) | 18/18 (100.00%) |
| negative | 0 | 0 | 0 | 0/0 (N/A) | 0/0 (N/A) | 0/0 (N/A) |
| rotated | 4 | 0 | 0 | 4/4 (100.00%) | 4/4 (100.00%) | 8/8 (100.00%) |
| scanned | 0 | 0 | 7 | 0/0 (N/A) | 0/7 (0.00%) | 0/7 (0.00%) |

| Category | Row shape | Cell exact | Numeric exact | CER | Paired coverage | Completion |
| --- | --- | --- | --- | --- | --- | --- |
| all | 11/33 (33.33%) | 161/405 (39.75%) | 43/113 (38.05%) | 52/800 (6.50%) | 177/405 (43.70%) | 37/37 (100.00%) |
| borderless | 0/3 (0.00%) | 0/31 (0.00%) | 0/11 (0.00%) | 0/0 (N/A) | 0/31 (0.00%) | 3/3 (100.00%) |
| degraded | 0/7 (0.00%) | 0/97 (0.00%) | 0/27 (0.00%) | 0/0 (N/A) | 0/97 (0.00%) | 7/7 (100.00%) |
| mixed | 2/3 (66.67%) | 27/35 (77.14%) | 8/13 (61.54%) | 25/135 (18.52%) | 35/35 (100.00%) | 3/3 (100.00%) |
| native | 7/9 (77.78%) | 103/103 (100.00%) | 24/24 (100.00%) | 0/518 (0.00%) | 103/103 (100.00%) | 9/9 (100.00%) |
| negative | 0/0 (N/A) | 0/0 (N/A) | 0/0 (N/A) | 0/0 (N/A) | 0/0 (N/A) | 4/4 (100.00%) |
| rotated | 2/4 (50.00%) | 31/42 (73.81%) | 11/11 (100.00%) | 27/147 (18.37%) | 39/42 (92.86%) | 4/4 (100.00%) |
| scanned | 0/7 (0.00%) | 0/97 (0.00%) | 0/27 (0.00%) | 0/0 (N/A) | 0/97 (0.00%) | 7/7 (100.00%) |

| Category | Missing rows | Extra rows | Missing cells | Extra cells | Lost values | Filled blanks |
| --- | --- | --- | --- | --- | --- | --- |
| all | 74 | 1 | 228 | 12 | 231 | 0 |
| borderless | 12 | 0 | 31 | 0 | 30 | 0 |
| degraded | 31 | 0 | 97 | 0 | 95 | 0 |
| mixed | 0 | 0 | 0 | 2 | 8 | 0 |
| native | 0 | 0 | 0 | 5 | 0 | 0 |
| negative | 0 | 0 | 0 | 0 | 0 | 0 |
| rotated | 0 | 1 | 3 | 5 | 3 | 0 |
| scanned | 31 | 0 | 97 | 0 | 95 | 0 |

| Category | Scheduled | ok | error | timeout | invalid\_output | unsupported | Negative pages | Alarm pages | Negative FP | Rejected | Failed negatives |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| all | 37 | 37 | 0 | 0 | 0 | 0 | 6 | 0 | 0 | 6 | 0 |
| borderless | 3 | 3 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| degraded | 7 | 7 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| mixed | 3 | 3 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| native | 9 | 9 | 0 | 0 | 0 | 0 | 2 | 0 | 0 | 2 | 0 |
| negative | 4 | 4 | 0 | 0 | 0 | 0 | 4 | 0 | 0 | 4 | 0 |
| rotated | 4 | 4 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| scanned | 7 | 7 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |

### Geometry (descriptive only)

| Category | Level | Eligible pages | Conditioning tables | Precision | Recall | F1 |
| --- | --- | --- | --- | --- | --- | --- |
| all | table | 0/37 (0.00%) | N/A | 0/0 (N/A) | 0/0 (N/A) | 0/0 (N/A) |
| all | cell | 0/37 (0.00%) | 0 | 0/0 (N/A) | 0/0 (N/A) | 0/0 (N/A) |
| borderless | table | 0/3 (0.00%) | N/A | 0/0 (N/A) | 0/0 (N/A) | 0/0 (N/A) |
| borderless | cell | 0/3 (0.00%) | 0 | 0/0 (N/A) | 0/0 (N/A) | 0/0 (N/A) |
| degraded | table | 0/7 (0.00%) | N/A | 0/0 (N/A) | 0/0 (N/A) | 0/0 (N/A) |
| degraded | cell | 0/7 (0.00%) | 0 | 0/0 (N/A) | 0/0 (N/A) | 0/0 (N/A) |
| mixed | table | 0/3 (0.00%) | N/A | 0/0 (N/A) | 0/0 (N/A) | 0/0 (N/A) |
| mixed | cell | 0/3 (0.00%) | 0 | 0/0 (N/A) | 0/0 (N/A) | 0/0 (N/A) |
| native | table | 0/9 (0.00%) | N/A | 0/0 (N/A) | 0/0 (N/A) | 0/0 (N/A) |
| native | cell | 0/9 (0.00%) | 0 | 0/0 (N/A) | 0/0 (N/A) | 0/0 (N/A) |
| negative | table | 0/4 (0.00%) | N/A | 0/0 (N/A) | 0/0 (N/A) | 0/0 (N/A) |
| negative | cell | 0/4 (0.00%) | 0 | 0/0 (N/A) | 0/0 (N/A) | 0/0 (N/A) |
| rotated | table | 0/4 (0.00%) | N/A | 0/0 (N/A) | 0/0 (N/A) | 0/0 (N/A) |
| rotated | cell | 0/4 (0.00%) | 0 | 0/0 (N/A) | 0/0 (N/A) | 0/0 (N/A) |
| scanned | table | 0/7 (0.00%) | N/A | 0/0 (N/A) | 0/0 (N/A) | 0/0 (N/A) |
| scanned | cell | 0/7 (0.00%) | 0 | 0/0 (N/A) | 0/0 (N/A) | 0/0 (N/A) |

</details>

<details>
<summary>PaddleOCR 3.8.0 — counts, content, failures and geometry</summary>

### Count proxy and recovery

| Category | TP | FP (extra) | FN (missing) | Precision | Recall | F1 |
| --- | --- | --- | --- | --- | --- | --- |
| all | 13 | 0 | 20 | 13/13 (100.00%) | 13/33 (39.39%) | 26/46 (56.52%) |
| borderless | 0 | 0 | 3 | 0/0 (N/A) | 0/3 (0.00%) | 0/3 (0.00%) |
| degraded | 2 | 0 | 5 | 2/2 (100.00%) | 2/7 (28.57%) | 4/9 (44.44%) |
| mixed | 2 | 0 | 1 | 2/2 (100.00%) | 2/3 (66.67%) | 4/5 (80.00%) |
| native | 4 | 0 | 5 | 4/4 (100.00%) | 4/9 (44.44%) | 8/13 (61.54%) |
| negative | 0 | 0 | 0 | 0/0 (N/A) | 0/0 (N/A) | 0/0 (N/A) |
| rotated | 3 | 0 | 1 | 3/3 (100.00%) | 3/4 (75.00%) | 6/7 (85.71%) |
| scanned | 2 | 0 | 5 | 2/2 (100.00%) | 2/7 (28.57%) | 4/9 (44.44%) |

| Category | Row shape | Cell exact | Numeric exact | CER | Paired coverage | Completion |
| --- | --- | --- | --- | --- | --- | --- |
| all | 8/33 (24.24%) | 60/405 (14.81%) | 8/113 (7.08%) | 259/534 (48.50%) | 120/405 (29.63%) | 37/37 (100.00%) |
| borderless | 0/3 (0.00%) | 0/31 (0.00%) | 0/11 (0.00%) | 0/0 (N/A) | 0/31 (0.00%) | 3/3 (100.00%) |
| degraded | 1/7 (14.29%) | 8/97 (8.25%) | 0/27 (0.00%) | 91/104 (87.50%) | 28/97 (28.87%) | 7/7 (100.00%) |
| mixed | 2/3 (66.67%) | 13/35 (37.14%) | 4/13 (30.77%) | 36/92 (39.13%) | 19/35 (54.29%) | 3/3 (100.00%) |
| native | 4/9 (44.44%) | 27/103 (26.21%) | 4/24 (16.67%) | 1/160 (0.62%) | 28/103 (27.18%) | 9/9 (100.00%) |
| negative | 0/0 (N/A) | 0/0 (N/A) | 0/0 (N/A) | 0/0 (N/A) | 0/0 (N/A) | 4/4 (100.00%) |
| rotated | 0/4 (0.00%) | 0/42 (0.00%) | 0/11 (0.00%) | 86/83 (103.61%) | 20/42 (47.62%) | 4/4 (100.00%) |
| scanned | 1/7 (14.29%) | 12/97 (12.37%) | 0/27 (0.00%) | 45/95 (47.37%) | 25/97 (25.77%) | 7/7 (100.00%) |

| Category | Missing rows | Extra rows | Missing cells | Extra cells | Lost values | Filled blanks |
| --- | --- | --- | --- | --- | --- | --- |
| all | 92 | 1 | 285 | 14 | 279 | 1 |
| borderless | 12 | 0 | 31 | 0 | 30 | 0 |
| degraded | 23 | 0 | 69 | 0 | 71 | 1 |
| mixed | 4 | 0 | 16 | 0 | 17 | 0 |
| native | 23 | 0 | 75 | 0 | 67 | 0 |
| negative | 0 | 0 | 0 | 0 | 0 | 0 |
| rotated | 6 | 1 | 22 | 11 | 22 | 0 |
| scanned | 24 | 0 | 72 | 3 | 72 | 0 |

| Category | Scheduled | ok | error | timeout | invalid\_output | unsupported | Negative pages | Alarm pages | Negative FP | Rejected | Failed negatives |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| all | 37 | 37 | 0 | 0 | 0 | 0 | 6 | 0 | 0 | 6 | 0 |
| borderless | 3 | 3 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| degraded | 7 | 7 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| mixed | 3 | 3 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| native | 9 | 9 | 0 | 0 | 0 | 0 | 2 | 0 | 0 | 2 | 0 |
| negative | 4 | 4 | 0 | 0 | 0 | 0 | 4 | 0 | 0 | 4 | 0 |
| rotated | 4 | 4 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| scanned | 7 | 7 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |

### Geometry (descriptive only)

| Category | Level | Eligible pages | Conditioning tables | Precision | Recall | F1 |
| --- | --- | --- | --- | --- | --- | --- |
| all | table | 37/37 (100.00%) | N/A | 13/13 (100.00%) | 13/33 (39.39%) | 26/46 (56.52%) |
| all | cell | 0/37 (0.00%) | 0 | 0/0 (N/A) | 0/0 (N/A) | 0/0 (N/A) |
| borderless | table | 3/3 (100.00%) | N/A | 0/0 (N/A) | 0/3 (0.00%) | 0/3 (0.00%) |
| borderless | cell | 0/3 (0.00%) | 0 | 0/0 (N/A) | 0/0 (N/A) | 0/0 (N/A) |
| degraded | table | 7/7 (100.00%) | N/A | 2/2 (100.00%) | 2/7 (28.57%) | 4/9 (44.44%) |
| degraded | cell | 0/7 (0.00%) | 0 | 0/0 (N/A) | 0/0 (N/A) | 0/0 (N/A) |
| mixed | table | 3/3 (100.00%) | N/A | 2/2 (100.00%) | 2/3 (66.67%) | 4/5 (80.00%) |
| mixed | cell | 0/3 (0.00%) | 0 | 0/0 (N/A) | 0/0 (N/A) | 0/0 (N/A) |
| native | table | 9/9 (100.00%) | N/A | 4/4 (100.00%) | 4/9 (44.44%) | 8/13 (61.54%) |
| native | cell | 0/9 (0.00%) | 0 | 0/0 (N/A) | 0/0 (N/A) | 0/0 (N/A) |
| negative | table | 4/4 (100.00%) | N/A | 0/0 (N/A) | 0/0 (N/A) | 0/0 (N/A) |
| negative | cell | 0/4 (0.00%) | 0 | 0/0 (N/A) | 0/0 (N/A) | 0/0 (N/A) |
| rotated | table | 4/4 (100.00%) | N/A | 3/3 (100.00%) | 3/4 (75.00%) | 6/7 (85.71%) |
| rotated | cell | 0/4 (0.00%) | 0 | 0/0 (N/A) | 0/0 (N/A) | 0/0 (N/A) |
| scanned | table | 7/7 (100.00%) | N/A | 2/2 (100.00%) | 2/7 (28.57%) | 4/9 (44.44%) |
| scanned | cell | 0/7 (0.00%) | 0 | 0/0 (N/A) | 0/0 (N/A) | 0/0 (N/A) |

</details>

## Environment and reproduction

Timing date: 2026-12-29. CPU host: 8 logical processors. Protocol 0.6.0; evaluator 0.3.0. 450 measured attempts, 200 excluded warm-ups (200 successful). 0 jobs changed status or output across repetitions within a mode.

PaddleOCR uses PaddlePaddle 3.3.1 and explicit CPU models, not the upstream model defaults. For a new comparison, prepare the dev and CI dataset locks and the local library checkout. `make benchmark` builds the current working tree and resolves PyPI versions again. Compare versions, model hashes, limits and locks with the two manifests in the JSON file. Timing depends on hardware and concurrent activity.

## Data

[Settings and results](data/summary.json) · [Quality](data/quality.csv) · [Timing by category](data/timing.csv) · [Geometry](data/geometry.csv)

[Benchmark history](https://github.com/mpa12/pdf-tables-to-json/commits/dev/docs/benchmark)
