# Architecture and data flow

[Start here](0_start_here.md) · [Build and usage](1_build_and_usage.md)

## Module boundaries

| Location / CMake target | Responsibility |
|---|---|
| `apps/` / ten executables | Protocol dispatch, positional arguments, exit codes, exception reporting |
| `src/pipeline/` / `process_pdf_core`, `process_pdf_debug_core` | In-memory orchestration and diagnostic subprocess orchestration |
| `src/image/` / transform cores and `line_detection` | Pixel transforms and shared line geometry |
| `src/pdf/` / transform cores and `raster_writer` | Poppler rendering, Cairo raster-PDF output |
| `src/ocr/` / `text_layer_pdf_core` | Region OCR, word coordinates, invisible PDF text assembly |
| `src/tables/` / `detect_tables_pdf_core`, `tables_to_json_core` | Page selection and ruled-cell reconstruction |
| `src/codes/` / `extract_codes_core` | Fixed domain-code selection from table JSON |
| `src/io/` / `parsing_io`, `cli_protocol` | Temporary resources, no-overwrite publication, subprocesses, binding protocol |

CLI entry points do not own image algorithms. Tests include headers and link the same core targets as the applications.

## Fast pipeline

`parsing::process_pdf::process_pdf(input, workers)` opens one PDF, allocates a result slot per source page, and launches up to `min(workers, page_count)` tasks. Each task claims a page index atomically and executes:

1. Render once through Poppler at 300 DPI into an owned BGR image.
2. Apply global contrast thresholding; convert the binary grayscale result back to BGR.
3. Remove small connected components.
4. Estimate skew and rotate onto an expanded white canvas when necessary.
5. Check whether a closed rectangular ruled region exists; discard other pages.
6. Initialize/reuse a worker-local Russian/English LSTM OCR engine and obtain words with coordinates.
7. Detect/export cells using the image and OCR word boxes.

Access to the shared Poppler document is serialized by a mutex. Pixel processing and recognition can run concurrently; an OCR engine is never shared between workers. Images are bounded by concurrent page work rather than total page count, but result tables remain in memory until final serialization. There is no hard memory limit: large rasters, OCR state, and high worker counts can consume substantial RAM.

A worker failure sets a stop flag. All tasks are joined before propagating the exception; already-running work may finish. JSON is assembled only after successful page processing. Results are collected by source order, not completion order. Retained-page numbering advances even if a selected page ultimately yields no exportable cells.

## Debug pipeline

`process_pdf_debug(input, binaries)` invokes six file-oriented tools in sequence with their default options. Each stage reopens the preceding PDF. Preprocessing and detection write raster PDFs; OCR overlays invisible text; export reads that PDF text through Poppler. See the [stage list](1_build_and_usage.md).

Helpers run through argument-vector subprocess APIs, not a shell. The CLI resolves the helper directory beside its own executable through `/proc/self/exe`. Stage output is kept for diagnosis, and a failed stage stops subsequent work. This path is not a transaction across all stages: already-published artifacts remain.

The fast path instead passes pixels and words directly between libraries. It neither creates searchable PDFs nor invokes helper executables. Re-rendering and text-layer extraction differences mean debug and fast results need not be byte-for-byte identical.

## Image, geometry, and text contracts

The shared detector header is [`src/image/line_detection.h`](../src/image/line_detection.h). `detect(image, Options)` returns centerline endpoints, predominant orientation, angle, and average stroke thickness. Its geometry combines axis-aligned dark runs with slanted line detection. `minimum_fraction` is a projection-length threshold relative to page width for horizontal lines or page height for vertical lines; `inclusive` controls the boundary comparison.

`rasterize(result, size)` constructs a mask from that geometry. It does not retrieve surrounding ink or dilate strokes. Consumers apply their own policies:

- Deskewing and red-line visualization use 10% minimum projections.
- Table-page detection, OCR cell discovery, and export use 2%.
- OCR selectively expands an erasure mask; export performs restricted grid repairs. Neither changes the shared detector contract.

The high-level image entry points expect normal page images in BGR (`CV_8UC3`). `remove_low_contrast` returns a single-channel binary image, so convert it to BGR before composing it with the other page functions. Image-space cells/masks use pixels with a top-left origin. OCR/export `Word` boxes use top-left coordinates in PDF points: `points = pixels * 72 / dpi`.

Useful interfaces:

| Header | Entry points / results |
|---|---|
| [`pdf/contrast_pdf.h`](../src/pdf/contrast_pdf.h) | `remove_low_contrast(image, threshold)` → binary image |
| [`pdf/denoise_pdf.h`](../src/pdf/denoise_pdf.h) | `remove_noise(image, max_area, threshold)` → cleaned BGR image |
| [`pdf/rotate_pdf.h`](../src/pdf/rotate_pdf.h) | `find_alignment(image)` → optional angle; `rotate_image(image, angle)` |
| [`tables/detect_tables_pdf.h`](../src/tables/detect_tables_pdf.h) | `has_table(image)` → boolean |
| [`ocr/text_layer_pdf.h`](../src/ocr/text_layer_pdf.h) | `recognize_image(bgr, ocr, image_dpi = 300)` → `vector<Word>` |
| [`tables/tables_to_json.h`](../src/tables/tables_to_json.h) | `extract_tables(words, image, dpi = 300)` → `vector<Table>`; `extract_page(page)` |
| [`codes/extract_codes.h`](../src/codes/extract_codes.h) | `extract_codes(tables)` → ordered JSON array |

For `recognize_image`, the caller supplies an initialized OCR engine and must not use it concurrently. The function validates a nonempty two-dimensional BGR image and positive DPI, leaves the input unchanged, clears recognition results, and restores page-segmentation mode. It returns outside text first, then cell words; callers should use coordinates, not vector order, to reconstruct layout.

`extract_tables` expects the same page image/coordinate frame as its words, with a matching DPI. `Table` is `vector<vector<string>>`, not a rectangle guaranteed to have equal row lengths. Neither this API nor the JSON schema carries span metadata. The default PDF path is calibrated at 300 DPI; some image heuristics use fixed pixel sizes even when a lower-level API accepts another DPI.

## File safety and integration

File tools write temporary files beside their destination and publish using a hard link that refuses existing entries, including symlinks. `io::Temporary` provides best-effort, nonthrowing cleanup during normal unwinding. This prevents a partially written final file from being published; it is not crash-durable storage or cleanup after forced termination. The filesystem must support hard links.

Core file APIs throw exceptions. CLI adapters translate them into exit statuses. The fast CLI temporarily suppresses stderr; embedding applications calling the core directly do not get that wrapper behavior.

The [JSON adapter](3_cli_json_protocol.md) wraps a legacy invocation in a child process with an invocation-specific working directory. It copies input, captures array output when needed, and reports absolute artifact paths. The caller owns workspace cleanup and process limits. The [PHP binding](../bindings/php/README.md) adds workspace management, response validation, and timeout handling; it does not install or embed the C++ runtime.

Treat processing as native document parsing, not a sandbox. Use private workspaces and appropriate process/container limits for untrusted input. Relative input validation alone does not restrict filesystem access to a sandbox. Password-requiring PDFs have no supported password option.

## Extending and diagnosing

- Adjust pixel algorithms in `src/image/`, not CLI wrappers; cover boundaries with synthetic images.
- Preserve the distinction between page selection, OCR cells, and exported cells. Their validation rules differ, so a positive detection result does not guarantee a nonempty table array.
- When adding options, update the positional parser, core validation, protocol allowlist, tests, and language bindings together.
- For missed tables, inspect preprocessing and geometry before changing OCR. For empty text in valid cells, check the text layer/models. For displaced text, check DPI and coordinate origins.
- Validate semantic accuracy in the consuming application. Successful processing means the algorithm completed, not that recognized values are correct.
