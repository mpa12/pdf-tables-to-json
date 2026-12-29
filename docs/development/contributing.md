# Contributing

**English** · [Русский](../ru/development/contributing.md)

[Development guide](README.md) · [Architecture](architecture.md) · [CLI reference](../reference/cli.md)

## Development environment

Run commands from the repository root. Use Docker for local development. You don’t need to install CMake or PDF and OCR libraries on your machine.

For a quick run, save your PDF as `documents/input.pdf`. After C++ changes, run the [formatting check](#formatting) before any project build, including Compose. The first build needs internet access to download dependencies and the OCR models pinned in [fetch-ocr-models.sh](../../scripts/fetch-ocr-models.sh).

```bash
LOCAL_UID=$(id -u) LOCAL_GID=$(id -g) docker compose up -d --build
docker compose exec -T pdf-tools pdf_extract_tables documents/input.pdf
docker compose down
```

Compose mounts the repository at `/project`, but the image contains the compiled tools. **Rebuild the image after changing native code.** Git ignores `documents/` and `output/`. Don’t commit private PDFs or generated files.

The runtime image contains no compiler or test executables. Use the Docker build stage for native tests.

## Build and test

### C++

Build all native tools and run the test suite:

```bash
docker build --target build --progress plain -t pdf-tools:dev-build .
```

The build runs CTest automatically. To rerun a category or selected cases from the resulting image:

```bash
docker run --rm --network none pdf-tools:dev-build ctest --test-dir /build -L unit --output-on-failure
docker run --rm --network none pdf-tools:dev-build ctest --test-dir /build -R '^table_extraction\.' --output-on-failure
```

Tests use GoogleTest and GoogleMock and link core libraries, not implementation `.cpp` files. Add coverage alongside the affected behavior:

- `tests/unit/`: algorithms and data structures in memory.
- `tests/integration/`: PDF, filesystem, and OCR integration.
- `tests/e2e/`: pipelines and the CLI JSON protocol.

Generate test images and PDFs so tests run without `documents/`. Use standard assertions and matchers. Use RAII to clean up temporary files. When fixing a bug, add a test that reproduces it. See [test conventions](../../tests/README.md).

### Line coverage

The README badge shows the percentage of executable lines in `src/` and `apps/` that the tests run. The coverage build uses GCC and gcov without optimization. It counts each line once, even when several binaries include the same header. Tests and third-party code do not count toward the total.

```bash
docker build --target coverage --progress plain -t pdf-tools:coverage .
docker run --rm --network none pdf-tools:coverage
```

After a successful [Build and test](https://github.com/mpa12/pdf-tables-to-json/actions/workflows/ci.yml) run on the default branch, GitHub Actions creates or updates `coverage.svg` on the `coverage-badge` branch. Only the publishing job needs write access to that branch. You can also run the workflow manually on another branch to check coverage without updating the badge.

## Formatting

After adding, editing or renaming C++ files, **check formatting after the last edit and before building the project**. The `analysis` stage adds clang-format 14 and clang-tidy 14 to `development`. Neither stage contains the checkout. Mount it at `/src`, including `.clang-format` and `.clang-tidy`. No configured build is needed for formatting.

```bash
docker build --target analysis --progress plain -t pdf-tools:analysis .
docker run --rm --network none -v "$PWD:/src:ro" pdf-tools:analysis cmake -P cmake/Format.cmake
```

To fix individual files, mount the source writable and pass only the paths you changed. For example, if you edited `src/pdf/render.cpp`:

```bash
docker run --rm --network none -u "$(id -u):$(id -g)" -v "$PWD:/src" \
    pdf-tools:analysis clang-format-14 -i src/pdf/render.cpp
docker run --rm --network none -v "$PWD:/src:ro" pdf-tools:analysis cmake -P cmake/Format.cmake
```

The full command `cmake -DFIX=ON -P cmake/Format.cmake` inside a writable analysis container can change unrelated files in `apps/`, `src/` and `tests/`. Review changes and rerun the check. A successful build does not replace it.

## Local analysis

All four switches in [Analysis.cmake](../../cmake/Analysis.cmake) default to `OFF`. They apply to project libraries and executables, including tests, not imported dependencies. Keep them off for releases, packaging and [performance comparisons](performance.md). **ASan/UBSan and TSan are mutually exclusive.** Use a fresh build directory per mode. CMake checks compiler support and links a probe for sanitizer modes, but a successful link does not prove the runtime can start.

Use Bash from the project root. Build the `analysis` image above first. The helper below runs each check in a new container with its own disposable `/tmp/check`. Source changes are visible through the read-only mount. No binaries are copied into the checkout.

```bash
docker build --target development --progress plain -t pdf-tools:development .
check_build() {
    local image=$1
    shift
    docker run --rm --network none -u "$(id -u):$(id -g)" -v "$PWD:/src:ro" \
        -e OMP_THREAD_LIMIT=1 -e UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 \
        "$image" sh -ec '
            cmake -S . -B /tmp/check -DCMAKE_BUILD_TYPE=Debug "$@"
            cmake --build /tmp/check --parallel 2
            ctest --test-dir /tmp/check --output-on-failure
        ' check "$@"
}
```

Run the modes separately in that shell:

```bash
check_build pdf-tools:development -DPDF_TOOLS_STRICT_WARNINGS=ON
check_build pdf-tools:analysis -DPDF_TOOLS_CLANG_TIDY=ON
check_build pdf-tools:development -DPDF_TOOLS_ASAN_UBSAN=ON -DCMAKE_EXE_LINKER_FLAGS=-no-pie
```

- **Strict warnings** add `-Wshadow`, `-Wformat=2` and `-Wfloat-conversion`, not `-Werror`. Review compiler output even on success.
- **clang-tidy** runs during compilation using the [project checks](../../.clang-tidy). CMake verifies that the check list loads. If needed, set `PDF_TOOLS_CLANG_TIDY_EXECUTABLE` to an executable path inside the container. A local clang-tidy 14 run completed with four reviewed integer-division warnings: the render width limit, two fixture row indices and a stepped grayscale fixture. These divisions intentionally discard the remainder. Check new diagnostics separately.
- **ASan/UBSan** checks memory access and undefined behavior. On the local Debian 12 GCC runner, even a minimal position-independent sanitizer executable sometimes failed at startup. The example uses `-no-pie` only for this diagnostic build. It allowed the suite to run with leak checks enabled. Cairo fixture tests use a [test-only main](../../tests/support/cairo_test_main.cpp) to release Cairo and Fontconfig caches after testing. No production cleanup or leak suppression is required.

**ThreadSanitizer** needs a compatible runner. To focus on worker handling, defer test discovery and run the two test executables directly. This checks both exit statuses even if one process fails:

```bash
docker run --rm --network none -u "$(id -u):$(id -g)" -v "$PWD:/src:ro" \
    -e OMP_THREAD_LIMIT=1 pdf-tools:development sh -ec '
        cmake -S . -B /tmp/tsan -DCMAKE_BUILD_TYPE=Debug -DPDF_TOOLS_TSAN=ON \
            -DCMAKE_GTEST_DISCOVER_TESTS_DISCOVERY_MODE=PRE_TEST
        cmake --build /tmp/tsan --parallel 2 --target test_pdf_extract_tables test_page_processing
        status=0
        for test in test_pdf_extract_tables test_page_processing; do
            /tmp/tsan/bin/"$test" --gtest_filter="*Workers:*Worker*" || status=$?
        done
        exit "$status"
    '
```

The local TSan binaries built and linked, but both exited 66 with `ThreadSanitizer: unexpected memory mapping` before any tests ran. `PRE_TEST` defers discovery; it does not fix that startup failure. There is **no race verdict**. Retry on a compatible runner without weakening the host or container security settings.

## C++ conventions

- Use C++17 and include the headers you use directly. Keep algorithms in `src/` and CLI adapters in `apps/`. Link core targets instead of including `.cpp` files.
- Name thresholds close to their use and state the units. Prefer named policies or scoped enums over unexplained flags. Preserve rounding order and inclusive boundaries in geometry code. Test values just inside and outside each limit.
- Make ownership clear. Use RAII for files, pages, images and engine state. Borrow read-only inputs by const reference. Document writable image views, buffer lifetimes and in-place changes. Check returned status and stream errors. Cleanup must not throw while an exception is in flight.
- Keep small tests independent of local PDFs. Use GoogleTest assertions and GoogleMock matchers. Cover output order, empty results and failure paths as well as successful extraction.

## Making changes

Preserve these public contracts:

- Fast processing writes a JSON array to stdout, creates no intermediate files, and preserves source-page order. JSON `page` is the retained-page index, not the original PDF page number.
- File-oriented tools do not overwrite existing outputs. Positional file tools require relative inputs. The fast CLI also accepts absolute inputs. Protocol paths are absolute.
- OCR words and images must use the same transformed coordinate frame and DPI. OCR engines are worker-local, never shared concurrently.
- Both positional and protocol debug runs must preserve the one-worker fast result in the same text mode.

For changes to extraction behavior, check the [design decisions](decisions/README.md) and [compare the output](quality.md) with a baseline. To claim better accuracy, use independently checked labels. Record new trade-offs with the decision and put reproducible measurements in `docs/development/experiments/`.

Before adding an operation or option, read the [architecture](architecture.md) and [protocol contract](../reference/json-protocol.md). Update these parts together:

- Core validation and positional arguments.
- Allowed protocol options and how they map to arguments.
- Response fields and output files.
- Tests and documentation.

Coordinate client changes with the separate [PHP binding repository](https://github.com/mpa12/pdf-tables-to-json-php).

## Maintain both languages

Update English and Russian pages together. For `docs/<path>.md`, edit `docs/ru/<path>.md` as well. At the repository root and in `tests/`, pair `README.md` with `README.ru.md`. Link to the corresponding translation below the title and use the reader’s language for the rest of the navigation. Translate heading fragments in links too. Keep code, CLI options and JSON examples identical. Share the original images, PDFs and data files.

With the test build image available, check local links, page pairs, examples and benchmark checksums:

```sh
docker run --rm --network none -v "$PWD:/project:ro" -w /project pdf-tools:dev-build python3 -I scripts/check-docs.py
```

On pull requests, CI warns if only one language changed. For the [benchmark](../benchmark/README.md), review the export in the separate benchmark checkout and run `make -C ../benchmark sync` from the library root. This updates both reports and both README summaries. Do not edit the generated sections by hand.

## Check the documentation examples

The [two report excerpts](../examples/README.md) are demonstrations, not ground truth or test dependencies. From the repository root with the rebuilt Compose service running, compare its output with both downloads:

```sh
(
  set -eu
  out=$(mktemp -d)
  for name in sistema railways; do
    docker compose exec -T -e OMP_THREAD_LIMIT=1 pdf-tools \
      pdf_extract_tables "docs/examples/$name.pdf" > "$out/$name.json"
    cmp "docs/examples/$name.json" "$out/$name.json"
  done
)
```

If a result changes, check the source page before updating the JSON or quoted rows. Keep the actual output, including mistakes. To update the [visual guide](../guides/how-it-works.md), use matching page 2 crops from the original and trace views 06, 11, 13 and 14. Do not publish full traces or private input files.

## Pull requests

Keep each pull request focused. Include:

- The problem and the intended behavior change.
- Tests and formatting checks run, including failures or skipped checks.
- Documentation updates for changed installation steps, options, or output contracts.
- For OCR or table-detection changes, a reproducible synthetic case or a shareable document with expected and actual results. Do not upload confidential documents.

Before submitting C++ changes, check formatting first, then run the native Docker build. Changes crossing the protocol boundary also need verification in the affected client repository. CI checks native tests and C++ formatting.

For packaging changes, see the separate [Debian packaging guide](packaging.md).

## Native verification

The [protocol tests](../../tests/e2e/test_cli_protocol.cpp) run all nine binaries and check responses, workspaces, output conflicts and failure cases. With the [build image](#build-and-test):

```sh
docker run --rm --network none pdf-tools:dev-build ctest --test-dir /build -R '^cli_protocol\.' --output-on-failure
```
