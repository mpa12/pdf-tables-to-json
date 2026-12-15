# Contributing

[Documentation](0_start_here.md) · [Architecture](2_architecture.md) · [Build and CLI reference](1_build_and_usage.md)

## Development environment

Use Docker for local native development; host-native CMake and PDF/OCR dependencies are not required. Run commands from the repository root.

```bash
LOCAL_UID=$(id -u) LOCAL_GID=$(id -g) docker compose up -d --build
docker compose exec -T pdf-tools process_pdf documents/input.pdf
docker compose down
```

Supply your own `documents/input.pdf`. Compose mounts the checkout at `/project`, but binaries are installed in the image: **rebuild after native source changes**. The first build requires network access to download system dependencies and pinned OCR models. `documents/` and `output/` are ignored local data; do not commit generated artifacts or private PDFs.

The runtime image contains no compiler or test executables. Use the Docker build stage for native tests.

## Build and test

### C++

Build all native tools and run the test suite:

```bash
docker build --target build --progress plain -t pdf-tools:dev-build .
```

The build runs CTest automatically. To rerun a category or selected cases from the resulting image:

```bash
docker run --rm pdf-tools:dev-build ctest --test-dir /build -L unit --output-on-failure
docker run --rm pdf-tools:dev-build ctest --test-dir /build -R '^table_extraction\.' --output-on-failure
```

Tests use GoogleTest and GoogleMock and link core libraries, not implementation `.cpp` files. Add coverage alongside the affected behavior:

- `tests/unit/`: algorithms and data structures in memory.
- `tests/integration/`: PDF, filesystem, and OCR integration.
- `tests/e2e/`: pipelines and the CLI JSON protocol.
- `tests/regression/`: dedicated external PDF fixtures; these tests skip when fixtures are not configured.

Prefer synthetic images and PDFs so ordinary tests need no files from `documents/`. Use standard assertions and matchers, with RAII cleanup for temporary resources. For a bug fix, add a regression case that demonstrates the failure. See [test conventions](../tests/README.md) and [external regression fixtures](../tests/regression/README.md).

### PHP

With PHP 8.3+ and Composer installed:

```bash
composer --working-dir=bindings/php install
composer --working-dir=bindings/php test
composer --working-dir=bindings/php lint
```

The contract tests use fake executables: they validate the binding, not native OCR. Laravel changes also need `composer --working-dir=bindings/php test:laravel` with Laravel dependencies installed; CI uses Laravel 12. See the [PHP testing guide](../bindings/php/README.md#testing-without-pdf-dependencies).

## Formatting

C++ uses clang-format **14**; PHP uses Laravel Pint's Laravel preset. For the C++ formatting script, install CMake and clang-format 14 on the host; native PDF dependencies and a configured build are not needed.

```bash
# Check formatting.
cmake -P cmake/Format.cmake
composer --working-dir=bindings/php lint

# Apply formatting.
cmake -DFIX=ON -P cmake/Format.cmake
composer --working-dir=bindings/php format
```

Keep formatting-only changes separate from unrelated behavior changes. See [formatter options](1_build_and_usage.md#code-style-checks).

## Making changes

Keep algorithms in `src/`; `apps/` should remain thin CLI adapters. Follow the existing naming, formatting, and module boundaries.

Preserve these public contracts:

- Fast processing writes a JSON array to stdout, creates no intermediate files, and preserves source-page order. JSON `page` is the retained-page index, not the original PDF page number.
- File-oriented tools do not overwrite existing outputs. Paths are relative in positional mode and absolute in protocol requests.
- OCR words and images must use the same transformed coordinate frame and DPI. OCR engines are worker-local, never shared concurrently.
- Fast and debug pipelines share algorithms but need not produce identical OCR text.

When adding an operation or option, update core validation, positional parsing, protocol allowlists and argument mapping, response/artifact handling, PHP methods and validation, tests, and documentation together. Read the [architecture](2_architecture.md) and [protocol contract](3_cli_json_protocol.md) before changing these boundaries.

## Pull requests

Keep each pull request focused. Include:

- The problem and the intended behavior change.
- Tests and formatting checks run, including failures or skipped checks.
- Documentation updates for changed installation steps, options, or output contracts.
- For OCR or table-detection changes, a reproducible synthetic case or a shareable document with expected and actual results. Do not upload confidential documents.

Before submitting, run the native Docker build for C++ changes, PHP tests for binding changes, and the relevant formatting checks. Changes crossing the protocol boundary need both suites. CI checks native tests, C++ formatting, PHP tests/formatting, and Laravel integration; external PDF regressions may remain skipped without their fixtures.

For packaging changes, see the separate [Debian packaging guide](11_packaging.md).
