# Optional code extraction from table JSON

[Start here](0_start_here.md) · [Table schema](9_table_export.md) · [Build guide](1_build_and_usage.md)

`extract_codes` is a domain-specific postprocessor with a fixed code allowlist. It is **not** a stage of either `process_pdf` or `process_pdf_debug`, and it is not a general schema inference or numeric-normalization tool.

## Usage and API

```sh
./build/bin/extract_codes tables.json
```

The input must be a relative path to an existing JSON file. Output is `output/codes/tables.json`; the extension is replaced with `.json` when necessary. Existing output is not overwritten. Protocol mode returns the decoded result as `data` and the file as `artifacts.output`.

Header: [`src/codes/extract_codes.h`](../src/codes/extract_codes.h).

- `parsing::extract_codes::extract_codes(const Json& tables)` returns an ordered JSON array without file I/O.
- `process_json(input)` reads, validates, transforms, and publishes a JSON file.
- `value_count(code)` defines the fixed selection policy; it is not configurable from the CLI.

## Input and selection policy

Input is an array of objects, each containing a `table` array of row arrays. Cells may be strings, numbers, or null; booleans, nested objects, and nested arrays are rejected. The `page` field is not required or used by this operation.

The current allowlist is implementation behavior, not an example document's contents:

| Code | Number of following cells selected |
|---|---|
| `1210`, `1230`, `1400`, `1500` | 3 |
| `2330`, `2400`, `4100`, `4200`, `4300` | 2 |

Each row is scanned left-to-right. A string must match a whole code after trimming surrounding spaces, tabs, carriage returns, and newlines. Numeric cells are compared through their JSON serialization. Once the first supported code is found, the following cells are values, even if they also resemble supported codes; the row is not scanned for another match.

## Result contract

Each matching row produces an object with a string `code` and a `values` array of the length in the table above.

- Missing, null, empty, or whitespace-only values become JSON `null`.
- Nonempty string values are preserved verbatim, including leading/trailing whitespace, internal spaces, parentheses, and line breaks.
- Numeric values are converted to JSON-formatted strings, not parsed into a domain-specific numeric representation.
- Extra cells are ignored. Matching rows retain input order; repeated codes are not merged.
- Absent codes are not synthesized. No matches yields `[]`.

The result does not include source page, row, or cell coordinates. Because table export represents merged cells as ragged rows, selection means the next serialized cells, not necessarily fixed physical columns. Validate suitability before using this postprocessor with a different document layout.

## Errors and tests

Malformed JSON, wrong structural types, unreadable input, occupied output paths, and write failures are errors. Input is unchanged and publication refuses overwrite. In protocol mode malformed/nonarray JSON is rejected as `invalid_input`; deeper structural errors raised by the legacy worker are reported as `processing_error`.

[`tests/unit/test_extract_codes.cpp`](../tests/unit/test_extract_codes.cpp) tests selection, first-match behavior, missing/empty values, ordering, and type validation using synthetic JSON. [`tests/integration/test_extract_codes_io.cpp`](../tests/integration/test_extract_codes_io.cpp) covers file handling.

```sh
ctest --test-dir build -R '^extract_codes$' --output-on-failure
```
