# Regression tests with real PDFs

Each test needs a specific PDF with a text layer. An arbitrary file from `documents/` won’t work. The tests only read the PDFs and create no files alongside them.

| CTest | CMake FILEPATH | Expected data |
| --- | --- | --- |
| `tables_regression.TablesRegression.Original` | `TABLES_REGRESSION_PDF` | Page 2: rows 1220 / 2 619 and 1230 / 2 843 795; page 4: 1420 / 660 |
| `tables_regression.TablesRegression.V2` | `TABLES_REGRESSION_V2_PDF` | Page 2: full row 1210 / 15 400 / 12 368 / 13 847 |

See `test_tables_regression.cpp` for the exact text of each row, including labels and values in the other columns.

Set the matching CMake cache variable to the absolute path of the PDF. If you run tests in a container, the file must be available at that path inside the container.

If the path is empty, the test calls `GTEST_SKIP()` and CTest reports `Skipped`. If you set a path but the file is missing, unreadable or the wrong PDF, the test fails.

The repository doesn’t include these PDFs. The tests never select files automatically. If you add the PDFs, document each file’s source, redistribution terms and SHA-256 checksum.
