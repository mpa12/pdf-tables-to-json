# CLI protocol v1

**English** · [Русский](../ru/reference/json-protocol.md)

[Start here](../getting-started/quickstart.md) · [CLI reference](cli.md) · [PHP binding](https://github.com/mpa12/pdf-tables-to-json-php)

If you only need a table array, use the [direct CLI](cli.md#call-from-another-program). Choose the protocol for structured errors, separate workspaces or a custom output path.

All nine tools accept `binary --request-json /absolute/request.json`. The executable selects the operation. For example, to extract tables, create an empty private directory for this job and save the following as `request.json`, replacing the paths with your own:

```json
{
  "protocolVersion": 1,
  "input": "/data/invoice.pdf",
  "workspace": "/jobs/invoice-001",
  "options": {"workers": 2, "textMode": "auto"}
}
```

```sh
pdf_extract_tables --request-json /data/request.json
```

On success, read the [table array](json-output.md#output-contract) from `data`. The protocol also saves a copy at `artifacts.output`. Do not reuse the workspace, even after a failure.

**Debug extraction.** Run `pdf_extract_tables_debug` with the same request but omit `workers`. It runs the [one-worker trace](../guides/visual-debugging.md) and returns `data` plus paths to the report, annotated PDF and table JSON. Clients that require the old stage files must update their [artifact handling](#response).

## Request

For a PDF transform such as `pdf_deskew`, use a PDF destination:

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
| `pdf_extract_tables_debug` | `textMode`: string `auto` or `native` (`auto`); always one worker |
| `pdf_deskew`, `pdf_highlight_lines`, `pdf_filter_table_pages`, `pdf_extract_tables_from_text_layer` | none |

Language identifiers contain ASCII letters, digits and underscore. Language availability is checked by the existing OCR stage.

## Calling the adapter

The adapter runs the positional command in a child process using Linux `/proc/self/exe`. It does not change the caller’s working directory or create the workspace root. To run the transform above:

```sh
pdf_deskew --request-json /absolute/request.json
```

For `pdf_extract_tables`, omit `output` or give it a JSON destination such as `/absolute/tables.json`. You can set either option or both. For example, use `"options": {"workers": 2, "textMode": "native"}`. The adapter passes the worker count followed by `--text-mode` and the value as separate arguments, without a shell.

- Omit `textMode` or use `"auto"` to check PDF words against the page and use OCR where needed.
- `"native"` uses only mapped PDF words. It never runs OCR. A table can contain only empty strings on an image-only page and still give `hasTables: true`. Both modes use the same `data` format and count retained pages from 1.
- Values are case-sensitive. Other strings, including `"automatic"` and `"ocr"`, and non-string values are invalid. Only `pdf_extract_tables` and `pdf_extract_tables_debug` accept `textMode`.

Unlike the positional command, `pdf_extract_tables` in protocol mode saves both the input copy and the result array. Use a new workspace for every retry. Separate workspaces prevent filename conflicts but provide no sandbox or timeout. Your program must limit resource use and clean up files.

## Response

On success, the tool exits with code 0. It writes one JSON document and a newline to stdout, with no progress messages. Worker diagnostics go to stderr. The fast command also forwards library warnings. For a table array without workspace files, use the [direct CLI](cli.md#end-to-end-extraction).

```json
{"protocolVersion":1,"status":"ok","artifacts":{"output":"/absolute/result.pdf"}}
```

PDF transforms omit `data`. `artifacts.output` points to the PDF they create.

**What `hasTables` means.** Detection and debug mode report whether the detector kept any pages. Extraction and export report whether the JSON array contains tables. A page can pass detection but yield no cells.

- `pdf_filter_table_pages` succeeds when no pages match. It responds with `artifacts: {}`, `hasTables: false`, and no `data` field. No requested output is created in this case.
- `pdf_extract_tables` and `pdf_extract_tables_from_text_layer` return the decoded table array as `data` and `hasTables` based on whether that array is nonempty. `artifacts.output` is the corresponding JSON file. The adapter captures the fast command’s stdout in `workspace/result.json`.
- `pdf_extract_tables_debug` returns the decoded table array as `data`. Its `hasTables` is true if `retainedPages` in the report is positive, even if `data` is empty. The [trace files](debug-report.md#trace-files) are in `workspace/output/debug/document/`. Keep them private: they include original pages and discarded readings.

Debug returns these three artifacts even when no pages were retained:

| Key | File | Contents |
| --- | --- | --- |
| `artifacts.report` | `report.json` | Page decisions, cell positions and OCR details |
| `artifacts.pdf` | `19_final_result.pdf` | Annotated final view |
| `artifacts.json` | `20_result.json` | Same array as `data` |

**Where files go.** `artifacts` lists absolute paths. If you set `output`, the adapter copies the main result there and reports the new path. For all three extraction commands this is the table JSON, including `[]` when nothing was exported. Debug reports the new path in `artifacts.json`; other commands use `artifacts.output`. The original files stay in the workspace.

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
- `processing_error`: worker failure (including malformed PDF), missing/invalid generated result, filesystem/publication failure or another runtime exception.

Check both the exit code and the full JSON response. A signal or a write error can cut the response short. Leftover files do not prove success.

The adapter exits with code 1 for handled errors, including invalid arguments and requests. Don’t use message text as an error identifier. It can change.
