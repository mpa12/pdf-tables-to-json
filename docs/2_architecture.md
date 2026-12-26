# Architecture and data flow

[Start here](0_start_here.md) · [Build and usage](1_build_and_usage.md)

## Module boundaries

The nine programs in `apps/` handle arguments, protocol dispatch, exit codes and error messages. The algorithms live in `src/`. Tests include headers and link the same core targets as the applications. See [CMakeLists.txt](../CMakeLists.txt) for the mapping from command names to targets.

| Location / CMake target | Responsibility |
|---|---|
| `src/pipeline/` / `process_pdf_core` | Schedule page workers, select a grid, combine native text and OCR, serialize ordered results |
| `src/pipeline/` / `process_pdf_debug_core` | Run standalone tools in sequence and check their artifacts |
| `src/image/` / transform cores, `line_detection`, fast binarization in `process_pdf_core` | Pixel operations and shared line geometry |
| `src/pdf/` / `pdf_render`, `raster_writer`, transform cores | Validate and render pages, wrap transforms, write raster PDFs with Cairo |
| `src/tables/` / `detect_tables_pdf_core`, `tables_to_json_core` | Select pages, repair rules, reconstruct cells, analyze structure, assign words and export tables |
| `src/ocr/` / `cell_recognition` | Clean borders, analyze layout, manage Tesseract state, read regions and evaluate retries |
| `src/ocr/` / `text_layer_pdf_core` | Use shared OCR preparation to create and overlay invisible PDF text |
| `src/io/` / `parsing_io`, `cli_protocol` | Temporary resources, file publication, subprocesses and the JSON adapter |

Fast extraction links `cell_recognition`, not `text_layer_pdf_core`. It creates no searchable PDF, starts no stage programs and never checks `output/`. The [borderless experiment](9_pdf_extract_tables_from_text_layer.md#borderless-tables-test-only-experiment) and [quality reports](12_quality.md) belong to test targets, not installed commands.

## Fast pipeline

1. [The scheduler](../src/pipeline/pdf_extract_tables.cpp) validates the file and worker count (1–32, default 2). `process_pdf` and `measure_pdf` use the same loop. It reserves one result per source page and, for diagnostics, one metrics record per page. Up to `min(workers, page_count)` asynchronous tasks claim indices from an atomic counter. Each task writes only its own page slots.
2. [`DocumentReader`](../src/pipeline/page_processing.cpp) owns the shared Poppler document. One mutex protects the page count, rendering and later text access. Under the lock, a worker loads a page, renders it once at 300 DPI and converts the borrowed BGR view to owned grayscale. The page and render die before the lock is released. Image processing and OCR run outside the lock.
3. [Grid selection](9_pdf_extract_tables_from_text_layer.md#fast-grid-selection) starts with a fixed threshold of 180. It can also try a local mean threshold. Each candidate has its own denoised image, optional rotation, segments, repaired mask and grid. The selector caches aligned grayscale and structural evidence on demand. Diagnostics request evidence for the winner even when there was no tie. They do not change the choice.
4. A rejected page or a retained frame with no cells needs no text access. Otherwise the worker loads the page again under the same lock, copies the native words and releases the lock **without rendering again**. It aligns the word boxes, assigns them by greatest overlap and checks them against the ink. Unsupported readings are discarded per cell, not mixed with replacement text.
5. The worker [cleans borders and prepares cells](8_pdf_add_text_layer.md#fast-cell-preparation). A `WorkerOcr` belongs to one task. It initializes its `rus+eng` engine only at the first usable layout, then reuses it across pages. Workers never share engines. Only requested cells undergo OCR, never outside text. The worker assigns the returned words and exports the selected grid without detecting it again.

The scheduler sets a stop flag on a worker exception or a failure to launch a task. In-flight work may finish. It calls `get()` on **all** launched futures before rethrowing the saved exception. No extraction error produces a partial positional JSON array. Only after success does the CLI call `write_result` in source order. Every retained page advances the one-based `page` index, even if it exports nothing. No tables gives `[]`.

The CLI flushes stdout and checks for errors. A failed write or signal can still truncate the stream. Check the exit code and parse the complete array. The CLI limits OpenCV to one thread per operation; calling `process_pdf` does not change global OpenCV settings. Only active pages need raster buffers, but results accumulate until serialization. See [CPU and memory](1_build_and_usage.md#cpu-and-memory) and [performance comparisons](13_performance.md).

## Debug pipeline

[Debug mode](../src/pipeline/pdf_extract_tables_debug.cpp) checks all six output paths and all six executable paths before starting. The CLI resolves helpers beside `/proc/self/exe`. It passes arguments directly, without a shell or a `PATH` search. Each [stage](1_build_and_usage.md#debug-pipeline) reads the previous PDF: contrast, denoising, deskewing, page filtering, text layering and finally text-layer export.

If filtering succeeds without a PDF, debug mode stops successfully before OCR and export. A failed launch, abnormal child exit or missing required artifact stops the pipeline. Earlier files remain available. Standalone OCR uses `qpdf` from `PATH` for assembly. Repeated rendering, different page selection, outside OCR and reading the new text layer back through Poppler can all make debug output differ from fast output.

## Image, geometry, and text contracts

- [`pdf_render`](../src/pdf/render.h) checks page dimensions, DPI, pixel counts, padded row width and storage arithmetic. These checks are not a memory budget. `pixel_view` and any subimages borrow the Poppler image's RGB or BGR storage. Keep the owner alive and unchanged, or copy the pixels. The standalone raster writer copies grayscale or BGR pixels into a Cairo-owned surface and checks the final PDF surface before publication.
- Standalone transforms normally take `CV_8UC3` BGR. Contrast returns a single channel. Fast processing uses `CV_8UC1` after rendering. Without rotation, aligned grayscale shares the source buffer. With rotation, the selected transform produces a cached image on the expanded canvas. Cell subimages can be writable views, not independent copies.
- [`line_detection::detect`](../src/image/line_detection.h) returns centerlines, orientation, angle and stroke thickness. Projection length is relative to page width for horizontal rules and height for vertical rules. Deskewing and highlighting use 10%; detection, cell discovery and export use 2%. `rasterize` draws geometry only. [Repair](9_pdf_extract_tables_from_text_layer.md#local-rule-repair) changes the geometry mask in place. [OCR erasure](8_pdf_add_text_layer.md#border-profiles) builds a separate mask for the pixels, not a new grid.
- Masks and cell interiors use top-left page pixels. `Word` boxes and physical cell bounds use top-left PDF points: `points = pixels * 72 / dpi` (100 pixels at 300 DPI = 24 points). Use the [coordinate helpers](../src/pdf/coordinates.h). Apply the same [rotation](6_pdf_deskew_and_pdf_highlight_lines.md#fast-pipeline) to unrounded word edges in pixel space, then convert the enclosing box back to points. Tesseract boxes already include the recognition rectangle offset. Never add it a second time.

Useful interfaces:

| Header | Entry points / results |
|---|---|
| [`pdf/pdf_enhance_contrast.h`](../src/pdf/pdf_enhance_contrast.h) | `remove_low_contrast(image, threshold)` returns a binary image |
| [`pdf/pdf_denoise.h`](../src/pdf/pdf_denoise.h) | `remove_noise` returns a cleaned copy; `remove_noise_in_place` modifies its argument |
| [`pdf/pdf_deskew.h`](../src/pdf/pdf_deskew.h) | `find_alignment`, `find_table_alignment`, `rotation`, `rotate_image` |
| [`tables/pdf_filter_table_pages.h`](../src/tables/pdf_filter_table_pages.h) | `has_table(image)` and `has_table_mask(mask)` return a Boolean |
| [`ocr/cell_recognition.h`](../src/ocr/cell_recognition.h) | `recognize_image` reads outside text and cells; `recognize_cells` reads only supplied regions |
| [`tables/pdf_extract_tables_from_text_layer.h`](../src/tables/pdf_extract_tables_from_text_layer.h) | `extract_tables` takes words, image and matching DPI; `extract_page` reads a PDF page |

`Table` is a vector of rows of strings. Rows can differ in length. Neither this type nor the output JSON carries span metadata. The PDF path is calibrated at 300 DPI; some image heuristics use fixed pixel sizes even when a lower-level API accepts another DPI.

## File safety and integration

File tools require relative positional input paths; fast extraction also accepts absolute paths. File outputs are relative to the working directory. Tools finish writing in temporary storage on the destination filesystem. [`io::publish`](../src/io/files.cpp) creates the final name with a hard link. The filesystem must support hard links. An existing entry, even a dangling symlink or a file created after preflight, blocks publication. This is atomic for one final name, not a transaction across stages. `io::Temporary` attempts cleanup on return and exception without throwing. Neither crash durability nor cleanup after a forced stop is guaranteed.

The [JSON adapter](3_cli_json_protocol.md) claims a private, single-use workspace with `.cli-protocol`, stages `input/document.pdf` and runs the same executable in positional mode there. It sends progress to stderr and captures the fast array in `result.json`. A requested output can be on another filesystem: the adapter copies to a temporary file beside the destination, then hard-links it into place. A conflict returns `output_exists`. The adapter checks the flush of its single stdout response; a broken stream is not a reason to send another response.

Workspace files may remain even on failure. The caller owns cleanup, timeouts and resource limits. Relative path checks and private directories do not sandbox native PDF parsing. The [PHP binding](https://github.com/mpa12/pdf-tables-to-json-php) manages workspaces and responses separately from the native tools.

## Extending and diagnosing

- Keep pixel algorithms out of CLI wrappers. See [contributing](10_contributing.md) before adding options or changing contracts.
- For missed tables, check page selection and grid geometry before OCR. For empty cells, check the text layer and models. For displaced text, check the coordinate frame and DPI.
- A successful run or unchanged output does not establish accuracy. Check important values against the document or independent labels.
