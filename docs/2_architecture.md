# How extraction works

[Start here](0_start_here.md) · [Design decisions](decisions/README.md) · [C++ integration](cpp.md) · [Contributing](10_contributing.md)

Imagine a PDF with a cover page, a digital invoice and a scan of the same invoice. The extractor needs to answer two different questions: **where are the cells, and what is in them?** It finds the borders first. A text layer may be missing, incomplete or in the wrong place, so text alone does not determine the grid.

## Fast pipeline

1. **Find the grid.** Render each page once at 300 DPI. On clean pages a fixed brightness cutoff can be enough. Faint or uneven pages may need a second candidate, noise removal or deskew. [Grid selection](9_pdf_extract_tables_from_text_layer.md#fast-grid-selection) happens before any OCR. The cover page normally stops here.
2. **Locate the words.** For pages with cells, read the PDF words and move their boxes into the same frame as the grid. Each word goes to the cell it overlaps most. `native` mode exports these words directly. A digital invoice may be complete, but the scan will have empty strings.
3. **Check the reading direction and text in `auto` mode.** Remove borders from the images used for reading. Check each table for a quarter turn, then [compare the mapped words with the visible marks](8_pdf_add_text_layer.md#fast-cell-preparation). Keep reliable words and confirmed blanks. Read the remaining cells with OCR. A single invoice can use both sources.
4. **Export the rows.** Tables stay in document order. A merged cell contributes one string, so array positions alone cannot identify physical columns. The [JSON contract](9_pdf_extract_tables_from_text_layer.md#output-contract) explains which page numbers survive.

The only exception to finding borders first is a [C++ opt-in](9_pdf_extract_tables_from_text_layer.md#borderless-tables-c-opt-in) that can read PDF words on eligible rejected pages. Installed commands never enable it.

## Debug pipeline

[Detailed debug](debugging.md) observes the fast path with one worker. It records source pages, physical cell identities and their export positions as the work happens. The trace must not request extra readings or infer the original cell from an array index. It publishes `20_result.json` last, using the same serializer as the CLI.

### Legacy debug pipeline

[Legacy debug](debugging.md#legacy-debug-pipeline) runs the standalone programs in sequence. Repeated rendering and reading back an OCR text layer can change the result. Protocol v1 uses this path for debug, not the detailed trace.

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

## Ownership and concurrency

The [scheduler](../src/pipeline/pdf_extract_tables.cpp) gives each page its own result slot. Workers may finish out of order. On failure it stops assigning work and joins all launched jobs before propagating the error. Serialization starts only after successful processing. A later write failure can still truncate stdout.

[DocumentReader](../src/pipeline/page_processing.cpp) serializes page access, rendering and word reads on one shared document. The worker converts borrowed pixels to owned grayscale before releasing the render. Image processing and OCR happen outside the document lock. Each worker initializes its own OCR engine on demand and can reuse it across pages. See [CPU and memory](1_build_and_usage.md#cpu-and-memory).

## Image, geometry, and text contracts

- [`pdf_render`](../src/pdf/render.h) checks page dimensions, DPI, pixel counts, padded row width and storage arithmetic. These checks are not a memory budget. `pixel_view` and any subimages borrow the Poppler image's RGB or BGR storage. Keep the owner alive and unchanged, or copy the pixels. The standalone raster writer copies grayscale or BGR pixels into a Cairo-owned surface and checks the final PDF surface before publication.
- Standalone transforms normally take `CV_8UC3` BGR. Contrast returns a single channel. Fast processing uses `CV_8UC1` after rendering. Without rotation, aligned grayscale shares the source buffer. With rotation, the selected transform produces a cached image on the expanded canvas. Cell subimages can be writable views, not independent copies.
- [`line_detection::detect`](../src/image/line_detection.h) returns centerlines, orientation, angle and stroke thickness. Projection length is relative to page width for horizontal rules and height for vertical rules. Deskewing and highlighting use 10%; detection, cell discovery and export use 2%. `rasterize` draws geometry only. [Repair](9_pdf_extract_tables_from_text_layer.md#local-rule-repair) changes the geometry mask in place. [OCR erasure](8_pdf_add_text_layer.md#border-profiles) builds a separate mask for the pixels, not a new grid.
- Masks and cell interiors use top-left page pixels. `Word` boxes and physical cell bounds use top-left PDF points: `points = pixels * 72 / dpi` (100 pixels at 300 DPI = 24 points). Use the [coordinate helpers](../src/pdf/coordinates.h). Apply the same [rotation](6_pdf_deskew_and_pdf_highlight_lines.md#fast-pipeline) to unrounded word edges in pixel space, then convert the enclosing box back to points. Tesseract boxes already include the recognition rectangle offset. Never add it a second time.

## File safety and integration

File tools require relative positional input paths; fast extraction also accepts absolute paths. File outputs are relative to the working directory. Tools finish writing in temporary storage on the destination filesystem. [`io::publish`](../src/io/files.cpp) creates the final name with a hard link. The filesystem must support hard links. An existing entry, even a dangling symlink or a file created after preflight, blocks publication. This is atomic for one final name, not a transaction across stages. `io::Temporary` attempts cleanup on return and exception without throwing. Neither crash durability nor cleanup after a forced stop is guaranteed.

The [JSON adapter](3_cli_json_protocol.md) claims a private, single-use workspace with `.cli-protocol`, stages `input/document.pdf` and runs the same executable in positional mode there. It sends progress to stderr and captures the fast array in `result.json`. A requested output can be on another filesystem: the adapter copies to a temporary file beside the destination, then hard-links it into place. A conflict returns `output_exists`. The adapter checks the flush of its single stdout response; a broken stream is not a reason to send another response.

Workspace files may remain even on failure. The caller owns cleanup, timeouts and resource limits. Relative path checks and private directories do not sandbox native PDF parsing. The [PHP binding](https://github.com/mpa12/pdf-tables-to-json-php) manages workspaces and responses separately from the native tools.
