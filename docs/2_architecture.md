# Architecture and data flow

[Start here](0_start_here.md) · [Build and usage](1_build_and_usage.md)

## Module boundaries

The nine programs in `apps/` handle arguments, protocol dispatch, exit codes and error messages. The algorithms live in `src/`. Tests include headers and link the same core targets as the applications. See [CMakeLists.txt](../CMakeLists.txt) for the mapping from command names to targets.

| Location / CMake target | Responsibility |
|---|---|
| `src/pipeline/` / `process_pdf_core` | Schedule page workers, select a grid, combine native text and OCR, serialize ordered results |
| `src/debug/`, `src/pipeline/` / `process_pdf_debug_core` | Write the fast pipeline trace or run the legacy standalone tools |
| `src/image/` / transform cores, `line_detection`, fast binarization in `process_pdf_core` | Pixel operations and shared line geometry |
| `src/pdf/` / `pdf_render`, `raster_writer`, transform cores | Validate and render pages, wrap transforms, write raster PDFs with Cairo |
| `src/tables/` / `detect_tables_pdf_core`, `tables_to_json_core` | Select pages, repair rules, reconstruct cells, analyze structure, assign words and export tables |
| `src/ocr/` / `cell_recognition` | Clean borders, analyze layout, manage Tesseract state, read regions and evaluate retries |
| `src/ocr/` / `text_layer_pdf_core` | Use shared OCR preparation to create and overlay invisible PDF text |
| `src/io/` / `parsing_io`, `cli_protocol` | Temporary resources, file publication, subprocesses and the JSON adapter |

Fast extraction links `cell_recognition`, not `text_layer_pdf_core`. It creates no searchable PDF, starts no stage programs and never checks `output/`. The fast core includes a [C++ option for borderless tables](9_pdf_extract_tables_from_text_layer.md#borderless-tables-c-opt-in), disabled in all installed commands. The [quality reports](12_quality.md) belong to test targets.

## Fast pipeline

1. [The scheduler](../src/pipeline/pdf_extract_tables.cpp) validates the file and worker count (1–32, default 2). `process_pdf` and `measure_pdf` use the same loop. It reserves one result per source page and, for diagnostics, one metrics record per page. Up to `min(workers, page_count)` asynchronous tasks claim indices from an atomic counter. Each task writes only its own page slots.
2. [`DocumentReader`](../src/pipeline/page_processing.cpp) owns the shared Poppler document. One mutex protects the page count, rendering and later text access. Under the lock, a worker loads a page, renders it once at 300 DPI and converts the borrowed BGR view to owned grayscale. The page and render die before the lock is released. Image processing and OCR run outside the lock.
3. [Grid selection](9_pdf_extract_tables_from_text_layer.md#fast-grid-selection) starts with a fixed threshold of 180. It can also try a local mean threshold. On clean pages the light path can use the fixed image without denoising or deskew. Full selection denoises and aligns each candidate independently. Both paths use the same line detection, repair and reconstruction. The selector caches aligned grayscale and structural evidence on demand. `measure_pdf` requests evidence for the winner even when there was no tie. This does not change the choice.
4. By default, rejected pages and retained frames with no cells need no text access. The C++ borderless option reads words once on eligible rejected pages under the same lock. Accepted virtual grids go straight to native export. For ruled cells the worker loads the page again under the same lock, copies the native words and releases the lock **without rendering again**. It aligns the word boxes and assigns them by greatest overlap. Explicit native mode exports these words directly.
5. Automatic mode [cleans borders and checks each cell](8_pdf_add_text_layer.md#fast-cell-preparation). If all cells have reliable words or are blank, the worker exports the grid without preparing OCR. Otherwise it clears unsupported readings and prepares only those cells. A `WorkerOcr` belongs to one task. It initializes its `rus+eng` engine only at the first usable layout, then reuses it across pages. Workers never share engines. Clipped OCR words go directly to the requesting cell, not through another page-wide overlap search. Both paths use the same grid export.

The scheduler sets a stop flag on a worker exception or a failure to launch a task. In-flight work may finish. It calls `get()` on **all** launched futures before rethrowing the saved exception. No extraction error produces a partial positional JSON array. Only after success does the CLI call `write_result` in source order. Every retained page advances the one-based `page` index, even if it exports nothing. No tables gives `[]`.

The CLI flushes stdout and checks for errors. A failed write or signal can still truncate the stream. Check the exit code and parse the complete array. The CLI limits OpenCV to one thread per operation; calling `process_pdf` does not change global OpenCV settings. Only active pages need raster buffers, but results accumulate until serialization. See [CPU and memory](1_build_and_usage.md#cpu-and-memory) and [performance comparisons](13_performance.md).

## Debug pipeline

The [default trace](../src/debug/trace_pdf.cpp) claims a fresh `output/debug/<stem>/` and attaches a [page observer](../src/debug/page_trace.h) to the fast scheduler with one worker. `process_page` uses the same reader, grid selection, native words, OCR and export as ordinary extraction. It never uses diagnostic PDFs as inputs. It writes [23 PDFs, a separate report and the fast result](1_build_and_usage.md#debug-pipeline).

`process_page` runs the [scan artifact detector](../src/image/scan_artifacts.cpp). It samples the original grayscale image in horizontal and vertical strips. A bright percentile in each strip reduces the effect of crossing text. The detector compares the median profile with nearby paper on both sides, then checks each narrow dip against individual strips. Width and position tolerances scale with DPI. A candidate must persist near both ends of the page, not just within a table. Dark marks, wide shading and weak or inconsistent dips do not qualify. Flat stripes need stronger edge evidence because they resemble pale rules.

The detector stores source-pixel rectangles, not a second page raster. File 01a overlays these rectangles on the unrotated page. File 01b shows the same footprint as a mask. Long gaps remain unmarked; a short interruption can include crossing ink. The mask is not an erasure instruction. A pale rule running to both page edges can look like a stripe, and a short, curved or slanted defect can go undetected. Ordinary automatic processing analyzes pages with ruled cells. Detailed debug also analyzes skipped pages for the previews. Both use the same detection pass and correction profiles.

File 01c previews the [grayscale correction](../src/image/scan_correction.cpp) in the same frame as 01. The correction estimates paper brightness along each band and on nearby parallel tracks. It uses a bright percentile to reduce the effect of ink. Short, dark, weak or inconsistent samples leave the pixels unchanged. Within a confirmed span, the correction multiplies each original pixel by the ratio of nearby to shaded paper brightness, capped at 1.8. The strongest gain wins at intersections. This can leave residual shading where shadows compound.

The correction stores short profiles, not page images. It returns an independent crop. For a crop on an already aligned page it uses the inverse of the selected rotation, including the canvas offset, to look up the nearest source profile sample. It does not rotate the crop or put erased borders back. Only the private preview requests the whole page. After native routing, an OCR cell near a band can receive a separate corrected crop for [artifact retries](8_pdf_add_text_layer.md#scan-artifact-retries). The grid, PDF word checks, first reading and column votes never use corrected pixels.

`detect_grid` copies each threshold image before in-place denoising only when tracing. It retains the denoised pixels across rotation and the aligned pixels across early rejection. Fixed and adaptive snapshots stay separate until selection. The observer writes the original grayscale and the candidate images before border erasure. It releases the snapshots before OCR. A skipped adaptive pass gets a labeled blank page, not another detection run. On the light path the denoise and deskew views show the unchanged fixed image and label each skipped step. The ordinary fast path creates no snapshots.

For [geometry diagnostics](../src/debug/geometry_pdf.cpp), the trace keeps detected segments and the original mask before any early return. When reconstruction runs, it edits a separate copy of the mask. The observer compares the two masks before OCR releases the repaired one. It uses the winner’s aligned grayscale image, including on rejected pages. No diagnostic runs detection or repair again.

The [table views](../src/debug/table_overlay.cpp) use `GridCell::bounds` in PDF points for drawing and `interior` in 300 DPI pixels to find room for labels. Table IDs follow nonempty contour groups sorted by top and left edges. Structural components can also include loose lines, so the trace links a group to its component through the cells’ graph vertices, not by list position. The selector and the trace share the same structure analysis.

[OCR diagnostics](../src/debug/ocr_pdf.cpp) read the actual erase mask before either input changes. `read_cells` records source and skip decisions against the physical grid cells, not the shorter queue of OCR requests. The queue borrows those records only when tracing. `select_reading` snapshots all evaluated candidates before moving the chosen one. `read_region` has already undone retry zoom and padding. The [attempt record](../src/debug/ocr_trace.h) adds only the cell origin to the word boxes and unpadded crop. The first crop stays separate from the chosen `ocr_bounds`.

The `cells_read` callback sees the prepared image, the grid after word assignment and the decisions for that page. In automatic mode it runs even when all text comes from the PDF, without requesting an OCR engine. Explicit native mode skips this callback and border cleanup. The trace saves the original mapped reading in both modes, before words can be cleared or moved. The grid and histories expire before the next page. The views share the same [physical order and IDs](../src/debug/table_order.h) and draw on separate PDF surfaces. No debug image or label goes back into extraction.

The [exporter](../src/tables/pdf_extract_tables_from_text_layer.cpp) optionally records the original group and cell pointers as it builds sorted, ragged rows, before moving the words. It applies the same table sort to the mapping and the exported values. `cells_exported` borrows that mapping and the actual strings for [PDF 19](../src/debug/final_pdf.cpp) and the [report](../src/debug/report.cpp). The report joins them to overlay IDs by physical identity, including groups or cells omitted by export. Logical ranges never come from JSON positions. Pages without cells get an empty table list at grid selection. `page_finished` adds the status and [shared metrics](../src/debug/metrics.cpp) to the current page and writes it to the report. It does not need the grid or any borrowed pointers.

The writer preflights every destination before extraction. It streams one report page at a time, keeping only the current page’s OCR history. The usual page metrics and extracted results remain until the worker joins. The report sums the same counters as `measure_pdf`; it does not rerun extraction. Ordinary extraction does not request the mapping or write diagnostics.

Each [stage writer](../src/debug/stage_pdf.cpp) streams pages to a temporary PDF. The footer uses 16 points per line below the 300 DPI raster. When the worker finishes, each writer checks Cairo finalization and closes its output stream before publishing its own file without overwriting. Checking the stream catches buffered write errors that Cairo can miss. Poppler checks each PDF page count without rendering. The writer closes and validates the streamed `report.json`, publishes it and then calls `write_result` on this run’s result. It checks both JSON files with a streaming parser before publishing each one. The last hard link, `20_result.json`, marks success. On failure, unpublished temporary files are removed and earlier publications remain.

### Legacy debug pipeline

[Legacy mode](../src/pipeline/pdf_extract_tables_debug.cpp) (`--legacy` or JSON protocol version 1) checks all six output paths and all six executable paths before starting. The CLI resolves helpers beside `/proc/self/exe`. It passes arguments directly, without a shell or a `PATH` search. Each [stage](1_build_and_usage.md#debug-pipeline) reads the previous PDF: contrast, denoising, deskewing, page filtering, text layering and finally text-layer export.

If filtering succeeds without a PDF, legacy debug mode stops successfully before OCR and export. A failed launch, abnormal child exit or missing required artifact stops the pipeline. Earlier files remain available. Standalone OCR uses `qpdf` from `PATH` for assembly. Repeated rendering, different page selection, outside OCR and reading the new text layer back through Poppler can all make legacy output differ from fast output.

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
