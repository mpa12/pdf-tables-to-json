# pdf-tables-to-json documentation

**English** · [Русский](ru/README.md)

[Install](getting-started/installation.md) · [Extract your first table](getting-started/quickstart.md) · [Try sample PDFs](examples/README.md) · [FAQ](faq.md)

Start with `pdf_extract_tables input.pdf`. The command prints a JSON array. You don't need to clean the PDF, run OCR separately or write intermediate files.

## Will it work on my PDF?

| What you see | What to expect |
|---|---|
| Cells with visible borders and selectable text | The extractor can read words directly from the PDF. |
| A scan or a mix of images and selectable text | The default mode can use Russian and English OCR for individual cells. |
| One heading across several columns | The heading appears once. Rows can have different lengths. |
| Several tables or a table split across pages | Each table on each page gets its own object. Pages are not stitched together. |
| Columns separated only by spaces | The installed tools require borders. There is a limited [C++ fallback](integration/cpp.md#borderless-tables-c-opt-in) for selectable text. |

## Guides

| I want to… | Read |
|---|---|
| Run the extractor locally | [Debian or Ubuntu](getting-started/installation.md) · [Docker](getting-started/installation.md#docker) · [Build from source](getting-started/installation.md#build-and-runtime-requirements) |
| Compare extraction accuracy, speed and memory use across libraries | [Benchmarks and methodology](benchmark/README.md) |
| Choose between PDF text and OCR | [Compare two reports](examples/README.md) · [Text modes](reference/cli.md#text-modes) |
| Understand a missing table or a wrong number | [Visual debugging](guides/visual-debugging.md) · [Common questions](faq.md) |
| See how a page turns into cells | [How extraction works](guides/how-it-works.md) |
| Save a shorter PDF or make a scan searchable | [Filter pages](guides/filter-pages.md) · [Add a text layer](guides/text-layer.md) |
| Inspect a difficult scan | [Faint borders](guides/contrast.md) · [Specks](guides/denoise.md) · [Tilt and lines](guides/deskew.md) |

## Reference and integration

- [CLI reference](reference/cli.md) — arguments, defaults, exit codes and output paths for all nine commands.
- [JSON output](reference/json-output.md) — page numbers, empty cells, merged cells and row order.
- [Calling from a program](reference/cli.md#call-from-another-program) — read stdout directly or use the [JSON protocol](reference/json-protocol.md) for structured errors and file destinations.
- [PHP and Laravel](https://github.com/mpa12/pdf-tables-to-json-php) · [C++ integration](integration/cpp.md).
- [Debug files and report fields](reference/debug-report.md) — look up a trace filename or match a cell to its source page.

Changing the extractor? See the [development guide](development/README.md) for architecture, tests, measurements and release procedures.
