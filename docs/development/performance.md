# Fast pipeline performance

**English** · [Русский](../ru/development/performance.md)

[Start here](../getting-started/quickstart.md) · [Quality and diagnostics](quality.md) · [Contributing](contributing.md)

Start with two workers. For a single page, extra workers cannot help. For a long scan, they can reduce elapsed time but increase peak memory because each active worker holds page images and may need its own OCR engine.

For example, in [one early run](experiments/performance.md#results), moving from two to four workers cut wall time from 139 to 113 seconds but increased peak memory from 631 to 936 MiB. Measure both on your own documents before increasing concurrency.

## Compare two builds

Measure **ordinary positional** `pdf_extract_tables`, not the debug pipeline, protocol adapter or `table_quality measure`. The latter can run extra structure analysis and excludes serialization. Use two Release build images with all [analysis options](contributing.md#local-analysis) off. The build stage has the pinned OCR models, installed tools and the test-only comparator. The example uses Python 3 inside the Linux build image for the clock and per-child resource usage, not as a project dependency.

Use Bash from the project root. Stop on any failed command. Put the exact PDF or fixed page sample in `documents/input.pdf`. If you make a sample, record the source hashes, page ranges and order, then reuse the **same file**. Keep input, stderr and output private. Use fresh tags and a new directory for each comparison. Never rebuild over the reference image or redirect into a previous run.

```bash
mkdir -p output
run=$(mktemp -d "$PWD/output/bench-XXXXXX")
before="pdf-bench:before-${run##*-}"
after="pdf-bench:after-${run##*-}"
docker build --target build --progress plain -t "$before" .
# After making the change and checking formatting, in the same shell:
docker build --target build --progress plain -t "$after" .
```

Run on an idle machine, one container at a time. Use identical CPU and memory limits that fit the host. Record the CPU model, kernel, Docker limits and any other load. Keep the same compiler, libraries, DPI (300), thread settings and models. Check the image IDs and the recorded hashes before interpreting differences. The CLI limits OpenCV threading; set `OMP_THREAD_LIMIT=1` before launching it.

```bash
bench() {
    local image=$1 side=$2
    mkdir "$run/$side" || return 1
    docker image inspect --format '{{.Id}}' "$image" > "$run/$side/image.id" || return 1
    docker run --rm -i --network none --cpus=8 --memory=6g --memory-swap=6g \
        -u "$(id -u):$(id -g)" -e OMP_THREAD_LIMIT=1 \
        -v "$PWD/documents/input.pdf:/input.pdf:ro" -v "$run/$side:/results" \
        "$image" python3 -I - <<'PY'
import hashlib, json, os, statistics, subprocess, time
from pathlib import Path
out = Path('/results')
with (out / 'environment').open('x') as log:
    for cmd in [['uname', '-a'], ['g++', '--version'], ['pdf_extract_tables', '--version'],
                ['dpkg-query', '-W', 'libtesseract5', 'libopencv-core406', 'libpoppler-cpp0v5'],
                ['sha256sum', '/input.pdf', '/usr/share/tesseract-ocr/5/tessdata/rus.traineddata',
                 '/usr/share/tesseract-ocr/5/tessdata/eng.traineddata']]:
        subprocess.run(cmd, stdout=log, check=True)
for workers in (1, 2, 4):
    times, peaks = [], []
    for i in range(6):
        name = f'w{workers}-{i}'
        path = out / (name + '.json')
        with path.open('xb') as stdout, (out / (name + '.stderr')).open('xb') as stderr:
            start = time.monotonic_ns()
            child = subprocess.Popen(['pdf_extract_tables', '/input.pdf', str(workers)],
                                     stdout=stdout, stderr=stderr)
            _, status, usage = os.wait4(child.pid, 0)
            seconds = (time.monotonic_ns() - start) / 1e9
            child.returncode = os.waitstatus_to_exitcode(status)
        peak = usage.ru_maxrss / 1024
        raw = path.read_bytes()
        print(name, child.returncode, seconds, peak, hashlib.sha256(raw).hexdigest(), flush=True)
        if child.returncode or not isinstance(json.loads(raw), list):
            raise SystemExit('Failed extraction: ' + name)
        if i:
            times.append(seconds)
            peaks.append(peak)
    print('medians', workers, statistics.median(times), statistics.median(peaks))
PY
}
bench "$before" before > "$run/before.log" && bench "$after" after > "$run/after.log"
```

Stop on failure. Each individual run line records the worker count and run index, exit code, elapsed seconds, peak MiB and stdout SHA-256. Index 0 is a warm-up for each worker count. Report the two medians over runs 1–5 separately and keep the raw values to show variation. Wall time runs from just before process launch through child exit, including stdout writes, not Docker startup. Linux `wait4` reports the individual child's maximum RSS in KiB. Divide by 1024 for MiB. This is not a sum across runs or a container memory measurement.

Compare every stdout file with the same reference, including across worker counts. This check also validates the table arrays with the [baseline comparator](quality.md#reading-a-comparison). Exit 0 from that comparator means it produced a report, **not** that the arrays match.

```bash
docker run --rm --network none -u "$(id -u):$(id -g)" -v "$run:/runs:ro" "$after" sh -ec '
    ref=/runs/before/w1-0.json
    for file in /runs/before/w*.json /runs/after/w*.json; do
        /build/bin/table_quality baseline "$ref" "$file" > /dev/null
        cmp "$ref" "$file" || { printf "Different output: %s\n" "$file"; exit 1; }
    done
'
```

If bytes differ, save the comparator report for each differing pair and inspect the arrays, diagnostics and stderr before attributing a speed change to an optimization. Compare medians at the **same** worker count: `100 * (after / before - 1)` is the percentage change for a positive baseline. A negative value means less time or memory. Compare one-worker time to N-worker time **within** a version for speedup. Identical predictions show stability on that input, not accuracy or a general performance guarantee.

### Checking scan correction costs

Keep single runs of whole documents separate from repeated runs of page samples. Use at least four pages per sample to exercise four workers. Include a page with a known crossing and a control with no retries. Compare every output within each build, including warm-ups. If the builds disagree, check each distinct pair against the same reference before interpreting the timings.

Use a separate measurement to compare `ocrCells`, `ocrCalls`, `ocrRetries`, `retriedCells` and `changedRetryCells`. The [private trace](experiments/grid.md#scan-artifact-checks) shows which cells used the two artifact retries. Do not count those attempts twice. A page with no retries can still incur the cost of scanning for bands. Automatic extraction checks the original render when the selected grid has cells, before it knows which cells can use PDF words. It samples both axes without transposing the page. Only candidate OCR regions get corrected copies, which can stay in memory until the batch finishes. The full-page mask and corrected preview are debug work, not part of the ordinary CLI benchmark.

## Recorded comparisons

- [Table rotation](experiments/performance.md#table-orientation-comparison): extra OCR calls on scans, including a missed performance target.
- [Office documents](experiments/performance.md#release-comparison-with-the-office-baseline): which pages benefited from the changes and which fell back to full processing.
- [Light grid selection](experiments/performance.md#light-grid-comparison): the cost of checking for a clean grid.
- [Earlier stage timings](experiments/performance.md#historical-measurements): why we kept full-page geometry but changed how workers load images for OCR.
