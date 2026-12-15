# CLI protocol v1

All ten executables accept `binary --request-json /absolute/request.json`. Positional legacy invocations remain unchanged. Protocol mode runs an isolated legacy child; it does not change the caller's working directory. Linux `/proc/self/exe` is required. Keep all debug stage binaries alongside `process_pdf_debug`.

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

`protocolVersion`, `input`, and `workspace` are required. `output` and `options` are optional; options defaults to `{}`. Unknown request fields and options are rejected. Version must be integer `1`, not a string, boolean or floating-point value. Paths must be absolute strings without NUL. Input must be a readable regular file (`extract_codes` takes a JSON table array, all other tools take PDF).

Workspace must be unique to this invocation and already exist. The adapter atomically claims `.cli-protocol` and refuses reuse. Reserved paths `input`, `output`, and `result.json` must not already exist. Input is copied to `workspace/input/document.pdf` (or `document.json`), independent of the original filename. Workspaces and generated files remain available after success or failure; their lifecycle belongs to the caller. Use a private workspace not writable by untrusted processes.

| Binary | Allowed options (defaults) |
| --- | --- |
| `process_pdf` | `workers`: integer 1–32 (2) |
| `contrast_pdf` | `threshold`: integer 0–255 (180) |
| `denoise_pdf` | `maxArea`: integer 1–1000 (4), `threshold`: integer 1–255 (245) |
| `text_layer_pdf` | `languages`: nonempty identifiers joined with `+` (`rus+eng`), e.g. `eng`, `rus+eng` |
| `rotate_pdf`, `red_lines_pdf`, `detect_tables_pdf`, `tables_to_json`, `extract_codes`, `process_pdf_debug` | none |

Language identifiers contain ASCII letters, digits and underscore. Language availability is checked by the existing OCR stage. Debug uses existing stage defaults, not configurable options.

## Response

Stdout contains exactly one JSON document and a newline; it contains no progress messages. Diagnostic output from workers goes to stderr (legacy `process_pdf` continues to suppress its library diagnostics). Exit status is zero on success.

```json
{"protocolVersion":1,"status":"ok","artifacts":{"output":"/absolute/result.pdf"}}
```

- PDF transforms omit `data` and return `artifacts.output` pointing to their generated PDF.
- `detect_tables_pdf` additionally returns `hasTables`; when no tables are found it succeeds with `artifacts: {}`, `hasTables: false`, and no `data` field. No requested output is created in this case.
- `process_pdf` and `tables_to_json` return the decoded table array as `data` and `hasTables` based on whether that array is nonempty. `artifacts.output` is the corresponding JSON file. `process_pdf`'s legacy stdout array is captured to `workspace/result.json`, not discarded or treated as diagnostics.
- `extract_codes` returns the decoded code array as `data` and its JSON file as `artifacts.output`.
- `process_pdf_debug` returns existing stage artifacts named `contrast`, `denoise`, `rotated`, `detected`, `textLayer`, `json`. It returns `hasTables` based on detected PDF existence and decoded table `data` when JSON was generated; otherwise `data` is `[]`. A no-tables result normally has only the first three artifacts.

Artifact paths are absolute. If `output` was requested, the principal artifact is copied there without replacing an existing entry and its reported path is updated. For array operations this means JSON; for debug this means the final JSON (`artifacts.json`). Debug with no tables does not publish an output. Output's parent directory must already exist. Existing destinations, including symlinks, are rejected before processing; publication also refuses concurrent overwrite. Publication copies to a sibling temporary file and atomically hard-links it to the destination without replacement; partial copies never become visible at the destination. The destination filesystem must support hard links. Other intermediate artifacts remain inside the workspace.

## Errors

Nonzero exit status and exactly one stdout JSON document:

```json
{"protocolVersion":1,"status":"error","error":{"code":"invalid_request","message":"..."}}
```

Codes:

- `invalid_request`: malformed request JSON, unsupported version, unknown field/option, wrong option type/range, invalid paths or unavailable/reused workspace.
- `invalid_input`: missing/unreadable/nonregular input or malformed/nonarray JSON for `extract_codes`.
- `output_exists`: requested destination already exists, including a publication race.
- `processing_error`: legacy stage failure (including malformed PDF), missing/invalid generated result, filesystem/publication failure or another runtime exception.

Do not infer success from leftover artifacts after an error. Messages are diagnostic text, not stable machine identifiers.

## Native verification

CMake registers `cli_protocol` with CTest. Its integration test executes all ten actual binaries, parses complete stdout strictly, checks no-table and full-table flows, options/version validation, missing input, isolated workspace reuse rejection, decoded arrays, artifact existence and paths, requested output publication, no-overwrite, and processing failures. Existing core/legacy tests remain registered.

```sh
cmake -S . -B build-bindings -DCMAKE_BUILD_TYPE=Release
cmake --build build-bindings -j4
ctest --test-dir build-bindings --output-on-failure
```
