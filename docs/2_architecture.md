# Architecture and data flow

[Start here](0_start_here.md) · [Build and usage](1_build_and_usage.md)

## Module boundaries

| Location / CMake target | Responsibility |
|---|---|
| `apps/` / nine executables | Protocol dispatch, positional arguments, exit codes, exception reporting |
| `src/pipeline/` / `process_pdf_core`, `process_pdf_debug_core` | In-memory orchestration and diagnostic subprocess orchestration |
| `src/image/` / transform cores and `line_detection` | Pixel transforms and shared line geometry |
| `src/pdf/` / transform cores and `raster_writer` | Poppler rendering, Cairo raster-PDF output |
| `src/ocr/` / `text_layer_pdf_core` | Region OCR, word coordinates, invisible PDF text assembly |
| `src/tables/` / `detect_tables_pdf_core`, `tables_to_json_core` | Page selection and ruled-cell reconstruction |
| `src/io/` / `parsing_io`, `cli_protocol` | Temporary resources, no-overwrite publication, subprocesses, binding protocol |

CLI entry points do not own image algorithms. Tests include headers and link the same core targets as the applications.

## Fast pipeline

`parsing::process_pdf::process_pdf(input, workers)` opens the PDF and reserves one result per page. It starts up to `min(workers, page_count)` tasks. Each task atomically claims a page and follows these steps:

1. Check the cropped page dimensions before rendering once at 300 DPI. Reject nonpositive dimensions and sizes that exceed signed integer limits for pixel counts or padded RGB row widths. This is not a memory budget.
2. Convert the borrowed BGR render to an owned grayscale image before releasing the Poppler page and lock. Do not retain a view of the render. Start with a threshold of 180. [Check for faint rules and uneven paper](4_pdf_enhance_contrast.md#fast-pipeline) before trying a local mean threshold.
3. Denoise and deskew each candidate, then check its line mask for a closed rectangle. Apply [local repairs](9_pdf_extract_tables_from_text_layer.md#local-rule-repair) before cell discovery. Pages without a closed rectangle have a [limited second chance](7_pdf_filter_table_pages.md#relationship-to-extraction). Compare connected groups of enclosed cells and use [line connectivity](7_pdf_filter_table_pages.md#structural-evidence-in-the-fast-pipeline) to resolve multi-cell ties.
4. Reuse the selected grid, including its [logical cell ranges](9_pdf_extract_tables_from_text_layer.md#logical-cell-ranges). After [table-based deskewing](6_pdf_deskew_and_pdf_highlight_lines.md#fast-pipeline), apply the same affine transform to the grayscale source and PDF word boxes. Reuse the aligned grayscale image for structure checks and OCR.
5. Only for pages with cells, reopen the page under the document lock to read word boxes without rendering again. Transform the boxes if needed and assign words by greatest overlap. Keep them if their boxes cover at least 95% of the dark pixels in the cell and pass the overlap and character checks. A short, detached horizontal stroke just left of the text can be a missing sign. Send that cell to OCR even when the stroke accounts for less than 5% of the ink. A plausible but incorrect text layer can still pass, including wrong digits inside a word box.
6. Run worker-local Russian/English OCR only in cells that need it. Start with the denoised image. If a cell looks blank, check the original for pale text away from borders. Choose the [segmentation mode](8_pdf_add_text_layer.md#cell-layout) from the cleaned ink and [retry doubtful cells](8_pdf_add_text_layer.md#selective-cell-retries) at most twice. Accept recovered pale text only at a mean OCR confidence of 80 or higher.
7. Export the same grid, including empty cells. No outside text is recognized.

A mutex lets only one worker access the Poppler document at a time. Workers can process images and run OCR in parallel. Each has its own OCR engine.

Only active pages need image buffers, but all tables stay in memory until the program writes JSON. There is no hard memory limit. Large images and many workers with separate OCR engines can use a lot of RAM.

If a worker fails, it sets a stop flag. Work in progress may finish. The core waits for every task before passing the error to the caller.

On success, the core returns page results in source order. The CLI then writes JSON, flushes stdout and checks for write errors. Every selected page counts toward `page`, even if it has no cells to export.

## Debug pipeline

`process_pdf_debug(input, binaries)` runs six tools in order with default settings. Each reads the PDF from the previous step. Preprocessing and detection save pages as images in a PDF. OCR adds invisible text, and export reads it with Poppler. See the [stage list](1_build_and_usage.md).

The CLI uses `/proc/self/exe` to find the six tools beside its own executable. It passes arguments directly to each tool without a shell.

If a stage fails, the pipeline stops. Earlier stages leave their files in place so you can inspect them.

Fast mode passes images and words directly between libraries. It runs no helper programs and creates no searchable PDF. Debug mode renders pages again and reads text from a PDF layer, so the results can differ.

## Image, geometry, and text contracts

The shared detector header is [`src/image/line_detection.h`](../src/image/line_detection.h). `detect(image, Options)` returns centerline endpoints, predominant orientation, angle, and average stroke thickness. Its geometry combines axis-aligned dark runs with slanted line detection. `minimum_fraction` is a projection-length threshold relative to page width for horizontal lines or page height for vertical lines; `inclusive` controls the boundary comparison.

`rasterize(result, size)` constructs a mask from that geometry. It does not retrieve surrounding ink or dilate strokes. Consumers apply their own policies:

- Deskewing and red-line visualization use 10% minimum projections.
- Table-page detection, OCR cell discovery, and export use 2%.
- OCR [checks local ink along cell edges](8_pdf_add_text_layer.md#border-profiles) to adjust a provisional erasure margin. Export performs restricted grid repairs. Neither changes the shared detector contract.

The standalone tools normally use BGR (`CV_8UC3`). The fast pipeline keeps thresholded pages single-channel (`CV_8UC1`) through denoising, alignment, line detection and rule repair. It releases the geometry and erasure masks before OCR. See the [performance measurements](13_performance.md).

Cells, masks, and `Word` boxes all use the top-left corner as the origin. Cells and masks use pixels. OCR and export use PDF points for word boxes: `points = pixels * 72 / dpi`. At 300 DPI, 100 pixels equal 24 points.

Useful interfaces:

| Header | Entry points / results |
|---|---|
| [`pdf/pdf_enhance_contrast.h`](../src/pdf/pdf_enhance_contrast.h) | `remove_low_contrast(image, threshold)` → binary image |
| [`pdf/pdf_denoise.h`](../src/pdf/pdf_denoise.h) | `remove_noise(image, max_area, threshold)` → cleaned BGR image |
| [`pdf/pdf_deskew.h`](../src/pdf/pdf_deskew.h) | `find_alignment(image)` → optional angle; `rotate_image(image, angle)` |
| [`tables/pdf_filter_table_pages.h`](../src/tables/pdf_filter_table_pages.h) | `has_table(image)` → boolean |
| [`ocr/pdf_add_text_layer.h`](../src/ocr/pdf_add_text_layer.h) | `recognize_image(bgr, ocr, image_dpi = 300)` → `vector<Word>` |
| [`tables/pdf_extract_tables_from_text_layer.h`](../src/tables/pdf_extract_tables_from_text_layer.h) | `extract_tables(words, image, dpi = 300)` → `vector<Table>`; `extract_page(page)` |

For `recognize_image`, the caller supplies an initialized OCR engine and must not use it concurrently. The function validates a nonempty two-dimensional BGR image and positive DPI, leaves the input unchanged, clears recognition results, and restores page-segmentation mode. It returns outside text first, then cell words; callers should use coordinates, not vector order, to reconstruct layout.

`extract_tables` expects the same page image/coordinate frame as its words, with a matching DPI. `Table` is `vector<vector<string>>`, not a rectangle guaranteed to have equal row lengths. Neither this API nor the JSON schema carries span metadata. The default PDF path is calibrated at 300 DPI; some image heuristics use fixed pixel sizes even when a lower-level API accepts another DPI.

## File safety and integration

Each tool writes a temporary file next to the destination. Once the file is complete, the tool creates a hard link at the final path. This requires a filesystem that supports hard links. An existing file or symlink blocks the operation.

`io::Temporary` tries to remove temporary files on normal exit or during exception handling. Cleanup never throws. This approach avoids exposing incomplete files but cannot guarantee data survives a crash or cleanup runs after a forced stop.

Core file APIs throw exceptions. CLI adapters translate them into exit statuses. The fast CLI leaves diagnostics on stderr and configures OpenCV for serial operations before launching page workers. Calling `process_pdf` directly does not change global OpenCV settings. See [CPU and memory](1_build_and_usage.md#cpu-and-memory) for the OCR environment setting.

The [JSON adapter](3_cli_json_protocol.md) wraps a legacy invocation in a child process with an invocation-specific working directory. It copies input, captures array output when needed, and reports absolute artifact paths. The caller owns workspace cleanup and process limits. The [PHP binding](https://github.com/mpa12/pdf-tables-to-json-php) adds workspace management, response validation, and timeout handling; it does not install or embed the C++ runtime.

Treat processing as native document parsing, not a sandbox. Use private workspaces and appropriate process/container limits for untrusted input. Relative input validation alone does not restrict filesystem access to a sandbox. Password-requiring PDFs have no supported password option.

## Extending and diagnosing

- Adjust pixel algorithms in `src/image/`, not CLI wrappers; cover boundaries with synthetic images.
- Preserve the distinction between page selection, OCR cells, and exported cells. Their validation rules differ, so a positive detection result does not guarantee a nonempty table array.
- When adding options, update the positional parser, core validation, protocol allowlist, tests, and language bindings together.
- For missed tables, inspect preprocessing and geometry before changing OCR. For empty text in valid cells, check the text layer/models. For displaced text, check DPI and coordinate origins.
- Validate semantic accuracy in the consuming application. Successful processing means the algorithm completed, not that recognized values are correct.
