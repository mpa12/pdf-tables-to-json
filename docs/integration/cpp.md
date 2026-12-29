# Embed the extractor in C++

**English** · [Русский](../ru/integration/cpp.md)

[Build from source](../getting-started/installation.md#build-and-runtime-requirements) · [Architecture](../development/architecture.md) · [JSON output](../reference/json-output.md#output-contract)

The package installs programs, not a C++ SDK. Use the source tree if you need per-page results or want to pass images in memory. For a separate process, use the [direct CLI](../reference/cli.md#end-to-end-extraction).

## Calling C++ directly

Headers live under `src/`. The CLI names differ from the C++ module names. For example, `pdf_extract_tables` links `process_pdf_core` and calls `parsing::process_pdf::process_pdf`. See the `add_tool` calls in [CMakeLists.txt](../../CMakeLists.txt) for the full mapping. Use these build-tree targets when embedding the checkout:

```cmake
add_subdirectory(path/to/pdf-tables-to-json pdf-tools-build)
add_executable(table_app main.cpp)
target_link_libraries(table_app PRIVATE process_pdf_core)
```

The containing CMake project should enable C++17. The subdirectory builds the project's tool targets as well. Tests can be disabled at configuration time with `-DBUILD_TESTING=OFF` when they are not wanted.

```cpp
#include "pipeline/pdf_extract_tables.h"
#include <exception>
#include <iostream>
#include <stdexcept>

int main() {
    try {
        using parsing::process_pdf::TextMode;
        const auto result = parsing::process_pdf::process_pdf("input.pdf", 2, TextMode::native);
        parsing::process_pdf::write_result(std::cout, result);
        std::cout.flush();
        if (!std::cout) throw std::runtime_error("Cannot write JSON.");
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
```

`process_pdf("input.pdf")` still uses two workers and `TextMode::automatic` (CLI `auto`). Pass a worker count from 1 to 32 before the mode. The example uses `TextMode::native` to disable OCR. The same optional final argument works with `measure_pdf(input, workers, pages, mode)` and, with `process_pdf_debug_core` and `debug/trace_pdf.h`, `parsing::debug::trace_pdf(input, nullptr, mode)`.

`process_pdf` returns a `ProcessingResult` with one `PageResult` per source page. Each entry contains `kept`, `tables`, and extraction `stats`. The function does not print JSON.

To export the retained pages, call `write_result`, then flush the stream and check for errors. `write_result` uses the same JSON serializer as `pdf_extract_tables_from_text_layer`.

File-based functions follow the CLI rules for input paths and output directories. If your application already has page images in memory, use `text_layer_pdf::recognize_image` and `tables_to_json::extract_tables`. See [architecture and contracts](../development/architecture.md).

The headers expose internal helpers as well as entry points. The project does not guarantee a stable binary ABI.

For an opt-in fallback on pages with selectable text but no rules, see [borderless tables](#borderless-tables-c-opt-in).

## Images in memory

```cpp
std::vector<parsing::tables_to_json::Word> recognize_image(
    const cv::Mat& bgr, tesseract::TessBaseAPI& ocr, int image_dpi = 300);
```

This function is declared in [cell_recognition.h](../../src/ocr/cell_recognition.h) in `parsing::text_layer_pdf`. The caller initializes `ocr` before calling and must not share it concurrently. Input must be a nonempty two-dimensional `CV_8UC3` BGR image with positive DPI. The input is not modified and no files or subprocesses are created.

Each word includes UTF-8 text and a box measured in PDF points from the top left (`72 / image_dpi` points per pixel). Text outside cells comes first, then cell text. Use the boxes to find each word’s position, not the order of the words.

The page guard in [tesseract_utils.h](../../src/ocr/tesseract_utils.h) clears recognition state and restores the original segmentation mode even if recognition throws. You can reuse the engine. Pass the same image and DPI to `tables_to_json::extract_tables` along with the words.

Header: [`src/tables/pdf_extract_tables_from_text_layer.h`](../../src/tables/pdf_extract_tables_from_text_layer.h).

- `parsing::tables_to_json::process_pdf(input)` writes a JSON file.
- `extract_tables(words, image, dpi = 300, stats = nullptr)` returns `vector<Table>` without PDF I/O or diagnostic output. Optional `ExtractionStats` receives the number of omitted words. Word boxes must be in PDF points in the image's top-left coordinate system, at the same DPI used for geometry conversion.
- `extract_page(page, stats = nullptr, has_text = nullptr)` optionally reports extraction statistics and whether usable text was found. The standalone processing wrapper emits warnings; extraction callers choose their own diagnostic policy.
- `Table` is `vector<vector<string>>`; `Word` stores `left`, `top`, `right`, `bottom`, and UTF-8 `text`.

Useful interfaces:

| Header | Entry points / results |
|---|---|
| [`pdf/pdf_enhance_contrast.h`](../../src/pdf/pdf_enhance_contrast.h) | `remove_low_contrast(image, threshold)` returns a binary image |
| [`pdf/pdf_denoise.h`](../../src/pdf/pdf_denoise.h) | `remove_noise` returns a cleaned copy; `remove_noise_in_place` modifies its argument |
| [`pdf/pdf_deskew.h`](../../src/pdf/pdf_deskew.h) | `find_alignment`, `find_table_alignment`, `rotation`, `rotate_image` |
| [`tables/pdf_filter_table_pages.h`](../../src/tables/pdf_filter_table_pages.h) | `has_table(image)` and `has_table_mask(mask)` return a Boolean |
| [`ocr/cell_recognition.h`](../../src/ocr/cell_recognition.h) | `recognize_image` reads outside text and cells; `recognize_cells` reads only supplied regions |
| [`tables/pdf_extract_tables_from_text_layer.h`](../../src/tables/pdf_extract_tables_from_text_layer.h) | `extract_tables` takes words, image and matching DPI; `extract_page` reads a PDF page |

`Table` is a vector of rows of strings. Rows can differ in length. Neither this type nor the output JSON carries span metadata. The PDF path is calibrated at 300 DPI; some image heuristics use fixed pixel sizes even when a lower-level API accepts another DPI.

## Borderless tables (C++ opt-in)

The fast C++ library can look for a table in aligned PDF words after the ruled selector rejects a page. This is **off by default**. Neither the positional commands nor the JSON protocol expose this option.

```cpp
#include "pipeline/pdf_extract_tables.h"

namespace fast = parsing::process_pdf;
auto pages = fast::process_pdf("input.pdf", 2, fast::TextMode::automatic,
                               fast::Borderless::enabled);
```

`measure_pdf` and `parsing::debug::trace_pdf` take the same final argument. Use `Borderless::disabled` or omit the argument for the usual behavior. Both text modes use **only original PDF words** in virtual cells. The option never enables OCR for a scan without a ruled grid.

- A retained ruled page wins, even if it contains only a fragment or exports no cells. The fallback does not look for a second table beside it. It skips deskewed pages, rotated PDF pages, crop boxes with an offset and pages whose rendered dimensions differ from the expected dimensions by more than one pixel.
- An eligible rejected page costs one extra PDF word read under the document lock, **not another render**. This includes pages that turn out to have no words or no table. The [word check](../development/measurement.md#pdf-word-evidence) must return `potentially_usable`. It cannot prove that the text is visible, correct or complete. No border removal, ink check, retry or OCR runs on virtual cells.

See [the borderless measurements and vector prototype](../development/experiments/alternatives.md) for known misses and the limits of these approaches.
