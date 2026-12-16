# Contributing

[Documentation](0_start_here.md) · [Architecture](2_architecture.md) · [Build and CLI reference](1_build_and_usage.md)

## Development environment

Run commands from the repository root. Use Docker for local development. You don’t need to install CMake or PDF and OCR libraries on your machine.

Save your PDF as `documents/input.pdf` before running the commands below. The first build needs internet access to download dependencies and the OCR models pinned in the Dockerfile.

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
docker run --rm pdf-tools:dev-build ctest --test-dir /build -L unit --output-on-failure
docker run --rm pdf-tools:dev-build ctest --test-dir /build -R '^table_extraction\.' --output-on-failure
```

Tests use GoogleTest and GoogleMock and link core libraries, not implementation `.cpp` files. Add coverage alongside the affected behavior:

- `tests/unit/`: algorithms and data structures in memory.
- `tests/integration/`: PDF, filesystem, and OCR integration.
- `tests/e2e/`: pipelines and the CLI JSON protocol.
- `tests/regression/`: dedicated external PDF fixtures; these tests skip when fixtures are not configured.

Generate test images and PDFs so tests run without `documents/`. Use standard assertions and matchers. Use RAII to clean up temporary files. When fixing a bug, add a test that reproduces it. See [test conventions](../tests/README.md) and [external regression fixtures](../tests/regression/README.md).

## Formatting

C++ uses clang-format **14**. For the C++ formatting script, install CMake and clang-format 14 on the host; native PDF dependencies and a configured build are not needed.

```bash
# Check formatting.
cmake -P cmake/Format.cmake

# Apply formatting.
cmake -DFIX=ON -P cmake/Format.cmake
```

Keep formatting-only changes separate from unrelated behavior changes. See [formatter options](1_build_and_usage.md#code-style-checks).

## Making changes

Keep algorithms in `src/`; `apps/` should remain thin CLI adapters. Follow the existing naming, formatting, and module boundaries.

Preserve these public contracts:

- Fast processing writes a JSON array to stdout, creates no intermediate files, and preserves source-page order. JSON `page` is the retained-page index, not the original PDF page number.
- File-oriented tools do not overwrite existing outputs. Paths are relative in positional mode and absolute in protocol requests.
- OCR words and images must use the same transformed coordinate frame and DPI. OCR engines are worker-local, never shared concurrently.
- Fast and debug pipelines share algorithms but need not produce identical OCR text.

Before adding an operation or option, read the [architecture](2_architecture.md) and [protocol contract](3_cli_json_protocol.md). Update these parts together:

- Core validation and positional arguments.
- Allowed protocol options and how they map to arguments.
- Response fields and output files.
- Tests and documentation.

Coordinate client changes with the separate [PHP binding repository](https://github.com/mpa12/pdf-tables-to-json-php).

## Pull requests

Keep each pull request focused. Include:

- The problem and the intended behavior change.
- Tests and formatting checks run, including failures or skipped checks.
- Documentation updates for changed installation steps, options, or output contracts.
- For OCR or table-detection changes, a reproducible synthetic case or a shareable document with expected and actual results. Do not upload confidential documents.

Before submitting, run the native Docker build for C++ changes and the formatting check. Changes crossing the protocol boundary also need verification in the affected client repository. CI checks native tests and C++ formatting; external PDF regressions may remain skipped without their fixtures.

For packaging changes, see the separate [Debian packaging guide](11_packaging.md).
