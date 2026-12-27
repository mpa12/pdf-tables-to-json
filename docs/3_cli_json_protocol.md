# CLI protocol v1

[Start here](0_start_here.md) · [Build and CLI usage](1_build_and_usage.md) · [PHP binding](https://github.com/mpa12/pdf-tables-to-json-php)

Use the JSON protocol to call the tools from another program. You won’t need to parse progress logs. Each tool checks for a protocol request in [`src/io/cli_protocol.cpp`](../src/io/cli_protocol.cpp) before reading positional arguments.

All nine tools accept `binary --request-json /absolute/request.json`. You can still use positional arguments directly.

Protocol mode runs the positional command in a child process. The caller’s working directory stays the same. This requires Linux `/proc/self/exe`. For `pdf_extract_tables_debug`, version 1 passes `--legacy` explicitly. Keep the six helper programs next to it. The [detailed positional trace](1_build_and_usage.md#debug-pipeline) is not a protocol option. It does not run in version 1. The 19 PDFs, `report.json` and `20_result.json` are not protocol artifacts, and the diagnostic report never appears on stdout.

## Request

```json
{
  "protocolVersion": 1,
  "input": "/absolute/input.pdf",
  "workspace": "/absolute/unique-existing-directory",
  "output": "/absolute/new-output.pdf",
  "options": {}
}
```

- Set `protocolVersion` to the integer `1`. Strings, booleans and floating-point values are invalid.
- Provide `input` and `workspace`. The input must be a readable regular PDF file.
- Use absolute paths without NUL characters. Pass them as strings.
- You can omit `output` and `options`. The default for `options` is `{}`.
- Unknown fields and options cause an error.

Create a private workspace for each request. Don’t let untrusted processes write to it. It must not contain `input`, `output` or `result.json`.

The adapter creates `.cli-protocol` atomically to prevent reuse. It copies the PDF to `workspace/input/document.pdf` regardless of its original name. Files remain after success or failure. Your program must clean them up.

| Binary | Allowed options (defaults) |
| --- | --- |
| `pdf_extract_tables` | `workers`: integer 1–32 (2), `textMode`: string `auto` or `native` (`auto`) |
| `pdf_enhance_contrast` | `threshold`: integer 0–255 (180) |
| `pdf_denoise` | `maxArea`: integer 1–1000 (4), `threshold`: integer 1–255 (245) |
| `pdf_add_text_layer` | `languages`: nonempty identifiers joined with `+` (`rus+eng`), e.g. `eng`, `rus+eng` |
| `pdf_deskew`, `pdf_highlight_lines`, `pdf_filter_table_pages`, `pdf_extract_tables_from_text_layer`, `pdf_extract_tables_debug` | none |

Language identifiers contain ASCII letters, digits and underscore. Language availability is checked by the existing OCR stage. Debug uses existing stage defaults, not configurable options.

## Calling the adapter

Save a request like the example above as an absolute-path JSON file, substituting your actual paths. Create a fresh private workspace first; the adapter does not create its root. For a PDF transform:

```sh
./build/bin/pdf_deskew --request-json /absolute/request.json
```

For `pdf_extract_tables`, omit `output` or give it a JSON destination such as `/absolute/tables.json`. You can set either option or both. For example, use `"options": {"workers": 2, "textMode": "native"}`. The adapter passes the worker count followed by `--text-mode` and the value as separate arguments, without a shell.

- Omit `textMode` or use `"auto"` to check PDF words against the page and use OCR where needed.
- `"native"` uses only mapped PDF words. It never runs OCR. A table can contain only empty strings on an image-only page and still give `hasTables: true`. Both modes use the same `data` format and count retained pages from 1.
- Values are case-sensitive. Other strings, including `"automatic"` and `"ocr"`, and non-string values are invalid. All other tools reject `textMode`, including legacy debug and standalone text-layer export.

**PHP client:** In the [separate client](https://github.com/mpa12/pdf-tables-to-json-php), add an optional string to the fast extraction request builder. Validate `auto` or `native` and send it as `options.textMode` alongside any `workers` setting. Omit it when unset for compatibility with older binaries. Do not send it for debug or change response decoding.

The executable selects the operation, not a request field. Paths containing spaces are JSON strings and should be shell-quoted when passed as the request filename.

Unlike the positional command, `pdf_extract_tables` in protocol mode saves both the input copy and the result array. Use a new workspace for every retry. Separate workspaces prevent filename conflicts but provide no sandbox or timeout. Your program must limit resource use and clean up files.

## Response

On success, the tool exits with code 0. It writes one JSON document and a newline to stdout, with no progress messages. Worker diagnostics go to stderr. The fast command also forwards library warnings. For a table array without workspace files, use the [direct CLI](1_build_and_usage.md#end-to-end-extraction).

```json
{"protocolVersion":1,"status":"ok","artifacts":{"output":"/absolute/result.pdf"}}
```

PDF transforms omit `data`. `artifacts.output` points to the PDF they create.

**What `hasTables` means.** Detection and debug mode report whether the detector kept any pages. Extraction and export report whether the JSON array contains tables. A page can pass detection but yield no cells.

- `pdf_filter_table_pages` succeeds when no pages match. It responds with `artifacts: {}`, `hasTables: false`, and no `data` field. No requested output is created in this case.
- `pdf_extract_tables` and `pdf_extract_tables_from_text_layer` return the decoded table array as `data` and `hasTables` based on whether that array is nonempty. `artifacts.output` is the corresponding JSON file. `pdf_extract_tables`'s legacy stdout array is captured to `workspace/result.json`, not discarded or treated as diagnostics.
- `pdf_extract_tables_debug` returns existing stage artifacts named `contrast`, `denoise`, `rotated`, `detected`, `textLayer`, `json`. It returns `hasTables` based on detected PDF existence and decoded table `data` when JSON was generated; otherwise `data` is `[]`. A no-tables result normally has only the first three artifacts.

**Where files go.** `artifacts` lists absolute paths. If you set `output`, the adapter copies the main result there and reports the new path. Other files stay in the workspace. For `pdf_extract_tables` and `pdf_extract_tables_from_text_layer`, the main result is the JSON array. For `pdf_extract_tables_debug`, it is the final JSON file (`artifacts.json`). If the detector keeps no pages, debug mode creates no file at `output`.

**How to choose `output`.** Create the parent directory first. Choose an unused filename on a filesystem that supports hard links. The adapter rejects existing entries, including symlinks, before processing.

The adapter copies the result to a temporary file in the destination directory, then creates a hard link at `output`. Readers never see a partial copy. If another process creates the destination first, the adapter leaves that file intact.

## Errors

Nonzero exit status and exactly one stdout JSON document:

```json
{"protocolVersion":1,"status":"error","error":{"code":"invalid_request","message":"..."}}
```

Codes:

- `invalid_request`: malformed request JSON, unsupported version, unknown field/option, wrong option type/range, invalid paths or unavailable/reused workspace.
- `invalid_input`: missing/unreadable/nonregular input.
- `output_exists`: requested destination already exists, including a publication race.
- `processing_error`: legacy stage failure (including malformed PDF), missing/invalid generated result, filesystem/publication failure or another runtime exception.

Check both the exit code and the full JSON response. A signal or a write error can cut the response short. Leftover files do not prove success.

The adapter exits with code 1 for handled errors, including invalid arguments and requests. Don’t use message text as an error identifier. It can change.

## Native verification

CMake discovers the GoogleTest cases under the `cli_protocol.` CTest prefix. Its integration test executes all nine actual binaries, parses complete stdout strictly, checks no-table and full-table flows, options/version validation, missing input, isolated workspace reuse rejection, decoded arrays, artifact existence and paths, requested output publication, no-overwrite, and processing failures. Existing core/legacy tests remain registered.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 2
ctest --test-dir build -R '^cli_protocol\.' --output-on-failure
```
