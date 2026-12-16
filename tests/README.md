# Tests

- `unit/` tests algorithms on images, tables and JSON in memory. These tests don’t read files, run OCR or start other processes. They still link to PDF and OCR libraries through the core libraries.
- `integration/` tests file operations, PDF conversion, text layer merging and OCR.
- `e2e/` tests the full PDF-to-JSON pipeline and the CLI protocol.
- `regression/` tests specific external PDFs. See the [PDF requirements](regression/README.md).
- `support/` contains shared test code, not tests.

If a regression test generates its own data, keep it with the other tests for that algorithm in `unit/`. Use `regression/` only for external PDFs.

## Writing tests

The tests use GoogleTest and GoogleMock. In `tests/CMakeLists.txt`, `gtest_discover_tests` registers each test separately.

- CTest name: `<tool>.<suite>.<case>`
- Executable: `test_<tool>`
- Main labels: `unit`, `integration`, `e2e`, `regression`
- Additional labels: `fast`, `pdf`, `ocr`, `tables`, `real-pdf`

OCR tests have longer timeouts.

Use `TEST` or `TEST_F` with standard `EXPECT_*` and `ASSERT_*` assertions. For strings and collections, use `EXPECT_THAT` with GoogleMock matchers such as `ElementsAre` and `HasSubstr`. Use `ASSERT_*` to check bounds and pointers before accessing an element or dereferencing a pointer.

Don’t write a custom `main()` or assertion helpers. Use RAII to remove temporary files and restore the working directory even if a test fails. Don’t replace PDF processing or OCR with mocks.

Test algorithms separately from PDF handling. Move repeated setup code to `support/`, but keep expected results with each test.

## Running tests

Build the project and run tests in Docker:

```bash
docker build --target build --progress plain -t pdf-tools:gtest-build .
docker run --rm pdf-tools:gtest-build ctest --test-dir /build -L unit --output-on-failure
docker run --rm pdf-tools:gtest-build ctest --test-dir /build -R '^table_extraction\.' --output-on-failure
docker run --rm pdf-tools:gtest-build /build/bin/test_contrast --gtest_list_tests
```

Only the build image includes `libgtest-dev` and `libgmock-dev`. With `-DBUILD_TESTING=OFF`, CMake skips the search for GoogleTest and GoogleMock.

## GitHub Actions

GitHub Actions runs `.github/workflows/ci.yml` on pushes and pull requests. You can also start it manually.

The `native` job uses the `build` stage of the project’s Dockerfile. It builds all tools and tests in Release mode, runs CTest with `--output-on-failure` and checks that the tools install correctly. It uses the same dependencies and OCR models as the local Docker build.

CTest marks the external PDF tests as `Skipped` because the repository doesn’t include those files. CI runs all other tests without filters.
