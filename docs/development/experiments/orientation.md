# Table rotation: fixtures and results

**English** · [Русский](../../ru/development/experiments/orientation.md)

[Quality guide](../quality.md) · [Automatic orientation results](#automatic-orientation-results) · [Reproduce the run](#reproduce-the-orientation-run) · [Report fields](../measurement.md#measuring-table-orientation)

## Table orientation baseline

The [orientation fixture](../../../tests/quality/orientation_fixture.cpp) draws each cell once from its text, column and spans. `native.pdf` has selectable text. `scan.pdf` contains only images of the same drawings rendered at 288 DPI, not physical scans. Both use the same PDF page rotations, applied **after** rasterization. The extraction resolution is 300 DPI. The [tests](../../../tests/e2e/test_orientation_corpus.cpp) check rendered ink against rotated upright ink, page frames, words, labels and representative upright predictions. The pipeline tests also check automatic corrections, ambiguous controls and private trace parity.

| Source pages in each PDF | Content |
| --- | --- |
| 1–4 | Mixed Russian and English invoice at 0°, 90°, 180° and 270° clockwise, with a spanning title, a two-row multiline cell, a date, a percentage, amounts and a blank |
| 5–7 | Same drawing at 90° + 2°, 180° − 2° and 270° + 2° |
| 8–10 | Upright drawing with PDF `/Rotate` of 90°, 180° and 270° |
| 11 | Content 270° and page 90° cancel |
| 12–15 | Numeric strings at all four turns |
| 16–19 | Small symmetric numeric controls at all four turns |
| 20 | Upright body with a vertical header |
| 21 | Upper English table at 180°, lower Russian table at 90° and an unrelated upright heading |

`expected.json` is the ordinary array for **either** PDF. It comes from the authored rows, never from OCR. Each page should be retained, so the expected retained index equals the source page. Keep ragged row lengths, punctuation, newlines and blanks. Check actual retained indices against `measure.pages` before interpreting a mismatch. A square grid can have the right row widths and still read backwards.

`labels.json` follows the authored order, not prediction order. Match by PDF, one-based `sourcePage` and physical table (`id`, rendered `center` in top-left PDF points and `uprightSize` in points). All turns are clockwise. `contentCW` is the quarter turn in the drawing; `pageCW` is the PDF page rotation. `correctionCW` undoes their sum modulo 360 **as rendered**: a displayed 90° table needs 270°, not 90°. Do not apply page metadata again. Keep the signed `skewCW` separate for deskew. `cells` lists the physical cells in authored row order with zero-based upright `row` and `column`, spans and vertical text flags. A row-spanning cell occurs only on its starting row. A label with `informative: false` records the geometric correction but does not claim that the values reveal it. Report these four ambiguous tables separately from the other 18 per PDF. Never infer a decision from matching text alone.

### Checking native orientation evidence

The [native PDF test](../../../tests/integration/test_native_orientation.cpp) checks the direction of each physical table before OCR. It passes the proposed correction to the table rotation helper and compares the resulting rows with the authored values. This isolates direction detection from the rest of the CLI.

Poppler C++ on Debian 12 (22.12) and Ubuntu 24.04 (24.02) exposes `text_box::rotation()` and, with `text_list_include_font`, the glyph writing mode. The word rotation counts clockwise quarter turns **as rendered**. The box is already in top-left PDF points in that frame. Invert the turn once for correction. For example, the same word on pages 2 and 8 has rotation 1 and needs 270°; on page 11 its rotation is 0. Deskew moves the box but does not add another quarter turn.

This is evidence about the PDF text layer, not a measurement of glyph shapes. Use only a recognized quarter turn with horizontal writing mode on the first glyph. Missing font information or vertical writing mode gives no direction. A rotated horizontal label is different from vertical writing. Mixed writing modes within a word, diagonal text and incorrect invisible text layers can be misleading. A tall box alone is not a direction.

`native_orientation` checks the assigned words against the aligned, border-cleaned page. It uses the normal coverage checks except for the search for a detached sign on the left, which requires an upright frame. Final coverage still checks that sign. A cell casts at most one vote, and conflicting known directions in one cell cancel its vote. The winner needs at least five cells and 75% of the reliable cell votes. Its cells must not all intersect one common row or column. The helper abstains on missing words, unknown directions, failed coverage, conflict, sparse or concentrated support. A confirmed 0° is distinct from abstention. The four small symmetric controls have only four cells each, even with native text.

### Selecting cells for image probes

The [sample selector](../../../src/ocr/orientation_samples.h) looks for text across different rows and columns. Blank cells, clipped text and single marks make poor samples. Selection is separate from voting: the selected text may look the same upside down.

The [unit tests](../../../tests/unit/test_orientation_samples.cpp) compare physical indices after exact turns, check a sparse table at 150, 300 and 600 DPI, and check the first batch on a 32 × 32 grid. The [scan test](../../../tests/e2e/test_orientation_corpus.cpp) checks the filled cells of the four invoice turns.

On each fixture PDF at 300 DPI, the full list included all 151 filled cells across the 18 informative tables and none of the 11 blanks. The first batches included 144 of those cells. On the four symmetric controls, the selector kept eight of 16 cells and skipped the eight single digits. These counts measure selection, not orientation accuracy. Joined letters, very faint text, crowded paragraphs and text close to a border can also be missed. Repeated marks or short rule fragments can resemble letters. A symmetric number may pass every check without revealing which way is up.

### Estimating the text axis

The hint only orders clockwise corrections. Horizontal text suggests 0° and 180° first, vertical text 90° and 270° first. The other two turns remain available if the first pair is inconclusive. An unknown axis calls for all four turns. The [unit tests](../../../tests/unit/test_text_axis.cpp) check exact turns, misleading crop shapes, mixed runs and the candidate order. The helper does not run OCR or change extraction.

For a separate measurement, we selected cells on the aligned, border-cleaned pages at 300 DPI before applying any quarter turn. We used the labelled turn only to match each physical index to its upright row and column. The expected axis flips for a quarter turn and flips again for a cell marked `vertical`. Results were the same **on each PDF**, native and scan:

- On the 18 informative tables, 139 of 151 selected crops had a hint (92.1%). All 139 agreed with the labels: 70 of 75 horizontal crops and 69 of 76 vertical crops, including the vertical header. First batches alone gave 132 hints for 144 crops, with no wrong axes.
- The 12 unknowns were the percentage in all 11 invoices and `Тула` on page 21. Each had only one aligned center among four or five components.
- On the four symmetric controls, all eight selected `808` crops had the correct axis. The eight lone digits were not selected. The axis cannot tell which end is up.

### Comparing OCR readings of one cell

The [scoring rules](../../../src/ocr/orientation_probe.cpp) start with the regular first-pass score, including confidence weighted by UTF-8 code points and penalties for suspicious or sparse fragments. Coverage uses all visible layout ink, including detached marks. Multiply the nonnegative score by coverage and by `0.5 + 0.125 × min(4, useful)`, where `useful` counts letters and digits. With none, the score is zero. Keep punctuation, signs and leading zeros in the literal comparison. Scores are not probabilities.

A vote needs at least two attempts and a winning reading that passes the regular quality checks, with at least two letters or digits making up at least half its characters. Identical winning text at another turn rules out a vote. The preferred pair can stop at a score of 82 or more with a lead of at least 14. Otherwise try the remaining turns, without repeating any. With an unknown axis, try all four from the start. After four turns the minimum score is 72 and the minimum lead is 9. The probe reports empty, weak, symmetric or ambiguous evidence separately from a decisive reading. See the [controlled comparisons](../../../tests/unit/test_orientation_probe.cpp) and [generated OCR tests](../../../tests/integration/test_orientation_ocr.cpp).

To calibrate, label the **text** direction independently of the table direction. Split by source document, keeping related rotations together. On the calibration set compare the preferred pair with all four turns, recording score, lead, wrong votes, abstentions and calls. Check short numbers, punctuation, pale scans and symmetric controls separately. Choose the score and lead limits to avoid wrong votes first, then compare abstentions and calls on held-out documents with the same models and DPI. A wrong axis can still produce a convincing pair, and different strings can look alike upside down.

We probed every selected crop on both 300 DPI fixtures, ignoring native words. We used the labelled turn only to match the physical cell and check its direction. The vertical header on page 20 needs 90° even though its table needs 0°. It gave that vote in both files, the only disagreement with the table direction in each. These are cell comparisons, not table decisions or transcription accuracy.

| Informative tables | Selected | Correct votes | Wrong votes | Weak | Ambiguous | Two / four calls | Total calls |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Native | 151 | 135 | 0 | 2 | 14 | 117 / 34 | 370 |
| Scan | 151 | 133 | 0 | 5 | 13 | 123 / 28 | 358 |

On the native fixture the probe abstained on nine percentages, six grouped amounts and one header. On the scan it abstained on ten percentages, three dates, four five-digit numbers and one header. On each PDF the eight additional symmetric controls all produced the same text at opposing turns and no votes, costing 32 calls. The full runs therefore used 402 calls for native and 390 for scan. These synthetic examples are not a validation set for physical scans.

### Deciding one turn per table

The [table decision helper](../../../src/pipeline/table_orientation.h) checks one physical group after word assignment and border cleanup. A native consensus ends the check before sample selection or OCR. Otherwise the helper starts a new vote count from image probes only. The optional private trace keeps the native evidence separate from the probes. Neither the decision nor the trace stores page pixels or recognized text.

Each distinct sampled cell can supply one vote. Check the first eight cells together, then up to four more at a time until a batch passes, the samples run out or 20 cells have been probed. A partial last batch counts. At least five cells must vote. The unique winner needs at least 70% of the votes and at least twice as many as the runner-up. Agreement is the largest vote count divided by all reliable votes, or zero when none vote. An abstention counts as a sample but not as a vote. With too little evidence the turn stays unknown, not 0°. The [unit tests](../../../tests/unit/test_table_orientation.cpp) cover ties, threshold boundaries, repeated cells and batch limits.

We ran the helper before any table rotation on all 22 labelled groups in each PDF. We matched each group by source page and physical center. No groups were missing or extra. On **each PDF**, all 18 informative decisions matched: 4/4 at 0°, 4/4 at 90°, 5/5 at 180° and 5/5 at 270° clockwise correction. The two tables on page 21 needed different turns. Only the vertical header on page 20 voted against its table in either file.

- Native: all 151 mapped cells on the informative tables voted. No probes ran.
- Scan: all 18 informative tables passed after eight samples each. Of 144 samples, 128 voted, four were weak and 12 were ambiguous. The probes made 340 OCR calls.
- Symmetric controls: all four per PDF stayed undetermined. The native controls had only four mapped cells each, below the native support threshold. In each PDF the eight sampled cells gave symmetric readings and no votes, costing 32 calls.

These are decisions on related synthetic examples, not measurements of final text quality, throughput or accuracy on physical scans.

### Before orientation correction

With the extraction code at `4eca0ba`, each PDF retained all 21 pages and exported all 22 tables and 178 cells. Row widths matched on 13 tables. The comparator matched 55/178 cells for native text and 41/178 for the scan. These are end-to-end matches, not isolated OCR scores: the reversed or transposed tables pair different cells.

Neither PDF matched any of the 14 rotated informative tables exactly. The four upright informative tables matched in the native PDF. Three matched in the scan, including the cancellation case. The scan with a vertical header had three text errors on page 20. Both PDFs matched two of four symmetric controls, including the half turn. These are baseline observations, not acceptance criteria or orientation decisions.

### Automatic orientation results

On **each** authored PDF, the pipeline retained 21/21 pages and matched 22/22 physical groups with no extras. All 18 informative decisions were correct: 4/4 upright, 14/14 corrected, none unknown. The native PDF used 18 native decisions and zero probes. The raster PDF used 144 image samples (128 votes, four weak and 12 ambiguous readings) and 340 probe calls. The four ambiguous controls per file were too small to probe. All remained undetermined. Only the vertical header disagreed with the winning direction in each PDF.

| Required clockwise correction | Native decisions | Scan decisions | Native exact cells | Scan exact cells |
|---|---:|---:|---:|---:|
| 0° | 4/4 | 4/4 | 36/36 | 33/36 |
| 90° | 4/4 | 4/4 | 36/36 | 36/36 |
| 180° | 5/5 | 5/5 | 45/45 | 44/45 |
| 270° | 5/5 | 5/5 | 45/45 | 45/45 |

The 98% decision target was met on these related examples, not established for new documents. There were no false rotations on the eight informative upright tables or either upright ambiguous control. All ten upright arrays matched the old values and structure. The scan still had three incorrect readings on page 20 and one on the corrected English table on page 21. Informative tables matched exactly in 18/18 native and 16/18 scan cases. The controls stayed in physical order: pages 17 and 19 differed from the upright labels, leaving 8/16 control cells correct in each PDF.

- Against the authored arrays, correct structures rose from 13 to 22 of 22 per file. Exact cells rose from 55 to 170 of 178 for native and from 41 to 166 of 178 for scan. Numeric matches rose from 33 and 27 respectively to 81/89 each. Neither result had a missing or extra row or cell, a filled blank or a lost nonempty value. Both preserved the 11 blanks, dates, percentages, signs, grouped amounts, leading zeros and multiline values. The native file still omitted three unrelated PDF words.
- Both files matched the authored table order and all 178 upright logical ranges, including all 22 merged cells, when checked in the actual table frames. The original physical ranges also matched the old trace. Simply rotating those old indices would disagree on 48 ranges per file: six invoices had an extra physical track near the two-row cell. This affects the physical view, not the reindexed export.
- Across both fixtures and four local samples, every one of the 18 ordinary arrays per input and build matched its own build's other runs byte for byte. All 36 separate measurements reproduced the parsed arrays. Both detailed traces for each input reproduced their own CLI bytes. Physical bounds, spans and table export indices were stable over 65 groups and 927 cells. No unturned cell changed text or export position.
- The four local samples had 21 exported tables and 571 cells. Three arrays were unchanged. In the first sample, one table changed from four rows of three cells to three rows of four. The page image is consistent with the 90° clockwise correction. A second sideways table had only one reliable vote and did not turn. These samples have no independent transcription or complete orientation labels. Do not count baseline agreement as accuracy. See [timings](performance.md#table-orientation-comparison) for the missed speed target.

### Reproduce the orientation run

Run in Bash from the repository root. Keep the directory private. Use a fresh tag and a new directory, and keep the original input bytes for the next build. The optional page selections below apply only to the corresponding local documents. Omit that loop for a synthetic-only run. Do not copy model predictions into the labels.

```bash
set -euo pipefail
mkdir -p output
run=$(mktemp -d "$PWD/output/orientation-XXXXXX")
image="pdf-orientation:before-${run##*-}"
git rev-parse HEAD > "$run/revision"
git status --short > "$run/status"
git diff HEAD > "$run/changes.patch"
git ls-files --others --exclude-standard -z -- tests src apps | tar -cf "$run/new-sources.tar" --null -T -
docker build --target build --progress plain -t "$image" .
docker image inspect --format '{{.Id}}' "$image" > "$run/image.id"
docker run --rm --network none -u "$(id -u):$(id -g)" -e OMP_THREAD_LIMIT=1 \
    -v "$PWD/documents:/docs:ro" -v "$run:/results" -w /results "$image" bash -ec '
    /build/bin/table_quality orientation-fixture fixture
    mkdir samples
    for pair in 1:1,7,25,33 2:4-7 3:8-11 4:1-4; do
        src=/docs/${pair%:*}.pdf
        test -f "$src" || continue
        printf "%s pages %s\n" "$src" "${pair#*:}"
        sha256sum "$src"
        qpdf --deterministic-id --empty --pages "$src" "${pair#*:}" -- "samples/private-${pair%:*}.pdf"
    done
    sha256sum fixture/* /usr/share/tesseract-ocr/5/tessdata/{rus,eng}.traineddata
    for pdf in fixture/*.pdf samples/*.pdf; do
        test -f "$pdf" || continue
        name=${pdf##*/}; name=${name%.pdf}
        sha256sum "$pdf"
        pdf_extract_tables "$pdf" 2 > "$name.fast.json" 2> "$name.stderr"
        /build/bin/table_quality measure "$pdf" 2 > "$name.measure.json"
    done
    for name in native scan; do
        /build/bin/table_quality ground-truth fixture/expected.json "$name.fast.json" > "$name.score.json"
    done
' > "$run/inputs.log"
```

For the next build, mount that same directory read-only and use a fresh output directory. The following comparison assumes the baseline names from the previous block. Use the same `run` variable and set `after` to the new Release image tag. Run diagnostic commands separately from timed CLI runs.

```bash
check=$(mktemp -d "$PWD/output/orientation-check-XXXXXX")
docker run --rm --network none --cpus=8 --memory=6g --memory-swap=6g \
    -u "$(id -u):$(id -g)" -e OMP_THREAD_LIMIT=1 \
    -v "$run:/before:ro" -v "$check:/results" -w /results "$after" bash -ec '
    q=/build/bin/table_quality
    for pdf in /before/fixture/*.pdf /before/samples/*.pdf; do
        test -f "$pdf" || continue
        name=${pdf##*/}; name=${name%.pdf}
        ln -s "$pdf" "$name.pdf"
        pdf_extract_tables "$name.pdf" 2 > "$name.fast.json"
        "$q" baseline "/before/$name.fast.json" "$name.fast.json" > "$name.changes.json"
        labels=()
        if [[ $pdf == /before/fixture/* ]]; then
            labels=(/before/fixture/labels.json)
            "$q" ground-truth /before/fixture/expected.json "$name.fast.json" > "$name.score.json"
        fi
        "$q" measure "$pdf" 2 "${labels[@]}" > "$name.measure.json"
        pdf_extract_tables_debug "$name.pdf"
        cmp "$name.fast.json" "output/debug/$name/20_result.json"
    done
'
```

Join `orientationQuality.matches` to the trace by source page and group. Compare `exportIndex` with the authored table order. Use `exportPosition` to check each string, including punctuation, blanks and missing values. Compare physical bounds and spans with the baseline trace separately. To check **upright** spans, follow the [frame test](../../../tests/e2e/test_orientation_corpus.cpp): select the grid, attach words, align and clean the images, then call `rotate_table` with the measured nonzero correction. Match the physical cell to `frame.cells[i]` by its original group index and cell index, not its position in a sorted view. Compare the reindexed starting row, column and spans with the authored cell at the export position. Use the original group if no turn was applied. Do not just rotate the old row and column numbers: the upright frame indexes the transformed geometry again.

For wall time and peak RSS, use the [ordinary CLI benchmark](../performance.md#compare-two-builds) on **each** saved PDF. Replace its input mount with the absolute path to that PDF and give each side a unique name, for example `before-scan`. Use 8 CPUs, 6 GiB memory with no extra swap, `OMP_THREAD_LIMIT=1`, and one warm-up followed by five timed runs for each of 1, 2 and 4 workers. Record the environment, individual outputs, times and peaks. Repeat `measure` separately at the same worker counts and compare its parsed `result` to ordinary stdout. Check for byte differences across repeats and workers within each build. Compare the two builds with `table_quality baseline` on ordinary arrays, older first. Report agreement only for private inputs without independent labels. Do not mix page samples with whole-document measurements.
