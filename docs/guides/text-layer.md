# Read text from a scan

**English** · [Русский](../ru/guides/text-layer.md)

[Start here](../getting-started/quickstart.md) · [Architecture](../development/architecture.md) · [Table export](../reference/json-output.md)

For **table values**, run `pdf_extract_tables input.pdf`. It can read a scanned cell next to a cell with selectable text. For a **searchable PDF**, use [the text-layer command](#cli-and-file-api) instead. You do not need to run both.

## CLI and file API

Choose one command. With [Docker](../getting-started/installation.md#docker), prefix it with `docker compose exec -T pdf-tools`.

```sh
pdf_add_text_layer input.pdf
# Alternative: English only, in a fresh workspace.
pdf_add_text_layer input.pdf eng
```

Use a relative input path. Both examples write to `output/text_layer_docs/input.pdf`. The tool never overwrites an existing file.

Install the Tesseract models for the languages you select. The default is `rus+eng`. To read English alone, pass `eng`.

In protocol mode, set `options.languages` to one or more identifiers separated by `+`. Each identifier must contain at least one character. Use only ASCII letters, digits, and underscores.

[`text_layer_pdf_core`](../../src/ocr/pdf_add_text_layer.h) provides `parsing::text_layer_pdf::process_pdf(input, languages = "rus+eng")`. It requires `qpdf` on `PATH`. The fast CLI links [cell recognition](../../src/ocr/cell_recognition.h) directly and uses `rus+eng`. It has no language argument.

The tool reads text outside cells and each readable cell once. It adds invisible text over the original pages, including blank pages. It does not remove existing text: running it on a searchable PDF can duplicate words. Rewriting the PDF can invalidate a digital signature. Keep the original.

If the command fails, check the selected language models, `qpdf`, temporary disk space and whether the output already exists. For an image already in memory, use [the C++ API](../integration/cpp.md#images-in-memory).
