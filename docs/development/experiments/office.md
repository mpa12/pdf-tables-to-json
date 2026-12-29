# Office documents: labels and release checks

**English** · [Русский](../../ru/development/experiments/office.md)

[Quality guide](../quality.md) · [Repeat the run](#repeat-the-run)

## Office-style baseline

The [fixture generator](../../../tests/quality/office_fixture.cpp) uses Cairo, DejaVu Sans and a fixed PDF creation date. These PDFs are **not** office exports or real scans. The labels come from the strings used to draw the cells, never from a prediction. The [tests](../../../tests/e2e/test_office_corpus.cpp) check page selection, both corners of every cell within 0.75 PDF points before OCR, and the exact exported strings separately.

`ruled.pdf` starts with a non-table page. Source pages 2–5 repeat the same seven-cell table with a shaded spanning header and thin blue rules. Page 2 has selectable text and a second two-cell table. Page 3 has only pixels. Page 4 adds one selectable heading outside the same scan. Page 5 has a selectable header and first column over a raster grid; the other values are pixels. The visible labels include `0012`, `-12,50`, `1 234,56`, a two-line Russian name and an empty cell. `borderless.pdf` has the same main table without rules or shading. Score it separately.

The fast path matched all five ruled tables, all 30 cells and all 17 numeric strings. It used 11 native cells, made 15 OCR calls without retries, skipped four blanks and omitted the heading. Standalone found the same five structures but matched only 15 cells, including the blanks: it has no OCR for the other 15. Both paths missed the borderless table. That is a missing table, not seven transcription errors. These results describe the synthetic fixture only.

### Release checks

Use the [office corpus](../../../tests/e2e/test_office_corpus.cpp) for physical cell boundaries, drawing labels and the source of each reading. It also compares the counters from a single observer with a four-worker measurement, separately from table text and timings. The [OCR tests](../../../tests/e2e/test_debug_ocr.cpp) cover partially selectable numbers and invalid mapped text: when U+FFFD is the only selectable word behind outlined digits, `auto` reads the digits and leaves the neighboring code alone. `native` keeps U+FFFD and makes no OCR attempt.

The [page tests](../../../tests/e2e/test_page_processing.cpp) check order across rotations, rejected pages and a retained frame that exports nothing. The [CLI tests](../../../tests/e2e/test_cli_protocol.cpp) compare the default, explicit modes, trace and protocol, including failure before publication. With an empty language directory, both modes read the clean digital grids. On the mixed fixture only `native` succeeded. Automatic extraction failed when it needed OCR, with no partial array or published result.

Against the [office baseline](performance.md#release-comparison-with-the-office-baseline), `table_quality baseline` found no missing or extra tables, rows or cells across ten inputs. The ordinary arrays were byte-identical on nine. On eight inputs we also compared physical bounds, logical rows and columns, spans and export positions in the two private traces. All 1,162 cells matched, including 33 spanning cells. A separate drawing with a two-column header, a two-row cell and intact and broken outer rules matched all ten labels and both spans in both builds.

- `ground-truth` matched all 30 ruled cells, 400 clean digital cells, 48 cells in the two-table variations and 13 cells in the partial-text and sign examples. Native mode matched all 400 clean cells but only 15 of 30 ruled cells. It cannot read pixels.
- The only changed array came from 25 positions of the [hidden white `X`](../measurement.md#cell-coverage). With the visible digits as labels, exact matches rose from 41 to 48 of 50 cells. Seven more cells went to OCR (16 → 23 calls, no retries). Two readings still included the hidden letter. No previously correct value changed.
- Both builds missed the borderless table. The [closed frame controls](grid.md#page-selection-and-structural-evidence) still include five false positives. The local Word and scan arrays matched (506 and 115 cells), but neither has independent labels. The two optional external regression tests were unavailable.

### Repeat the run

Use a new build tag and directory for each run. Run from the repository root in Bash. After C++ edits, check formatting in the [analysis image](../contributing.md#formatting) before building. Keep the tag, image ID, revision and any uncommitted changes with the results.

```bash
set -e
mkdir -p output
run=$(mktemp -d "$PWD/output/office-XXXXXX")
image="pdf-office:baseline-${run##*-}"
git rev-parse HEAD > "$run/revision"
git status --short > "$run/status"
docker build --target build --progress plain -t "$image" .
docker image inspect --format '{{.Id}}' "$image" > "$run/image.id"
docker run --rm --network none -u "$(id -u):$(id -g)" -e OMP_THREAD_LIMIT=1 \
    -v "$run:/results" -w /results "$image" bash -ec '
    q=/build/bin/table_quality
    "$q" office-fixture sample
    cd sample
    sha256sum *.pdf *.json /usr/share/tesseract-ocr/5/tessdata/{rus,eng}.traineddata > hashes
    for name in ruled borderless; do
        pdf_extract_tables "$name.pdf" 2 > "$name.fast.json"
        "$q" measure "$name.pdf" 2 > "$name.measure.json"
        pdf_extract_tables_from_text_layer "$name.pdf" > "$name.log" 2> "$name.stderr"
    done
    "$q" ground-truth retained.json ruled.fast.json > ruled.score.json
    "$q" ground-truth source.json output/json_docs/ruled.json > standalone.score.json
    "$q" ground-truth borderless.json borderless.fast.json > borderless.score.json
    "$q" ground-truth borderless.json output/json_docs/borderless.json > borderless.standalone.json
'
```

The generator refuses an existing directory. Fast `retained.json` expects pages 1–4. Standalone `source.json` expects pages 2–5. The standalone command needs a relative path, writes progress to stdout and publishes its array under `output/json_docs/`. It cannot read raster text. Do not remove the pixel-only values from its visible reference. Check `kept` first, then `detectedCells`, `exportedTables`, `correctStructureTables` and finally `differences`. A rejected page, a missing cell and a wrong string are different failures. Compare `measure.result` with parsed fast stdout, not with standalone stdout.

For wall time and peak RSS follow [Compare two builds](../performance.md#compare-two-builds), using the saved `sample/ruled.pdf` as the read-only `/input.pdf` mount. Use the same input bytes, 300 DPI, `rus+eng` models, `OMP_THREAD_LIMIT=1` and worker counts on both sides. Use `table_quality baseline` on the two ordinary fast arrays to check stability. Compare standalone files with other standalone files, not with retained-page arrays.

### Optional real exports

Use only authorized files. Save an actual export from Word, LibreOffice, Excel or 1C and a matching scan in ignored `documents/`. Record the application, version, export options, scan resolution, file hashes, page ranges and order. Check that the pages and values match visually. A creator field alone does not establish that the PDF is an unmodified export. Note any later processing. Do not call a rasterized export a physical scan.

For each input use a fresh ignored run directory. Mount the PDF read-only as `/results/input.pdf` with the working directory `/results`. Repeat the two CLI runs and `measure` above for `input.pdf`. Keep predictions, labels, stderr, differences and measurements private in `output/`. With no independent labels, report counts and agreement only. For accuracy, review the visible rows, merged boundaries, blanks and non-table pages independently for each input. Keep a source-page reference and an expected retained-page reference. Do not derive either from the pages the algorithm happened to select. For cross-tool comparisons without labels, map a copy of the fast array back to `sourcePage` using non-null `retainedPage` values in that same run's report. No external files are required in CI.
