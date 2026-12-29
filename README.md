# pdf-tables-to-json

[![Line coverage](https://raw.githubusercontent.com/mpa12/pdf-tables-to-json/coverage-badge/coverage.svg)](docs/development/contributing.md#line-coverage)

Extract tables with visible cell borders from digital and scanned PDFs as JSON. The tools run locally. They read selectable text and use Russian and English OCR when needed.

[Install](docs/getting-started/installation.md) · [Quickstart](docs/getting-started/quickstart.md) · [Examples](docs/examples/README.md) · [Benchmarks](#benchmarks) · [Documentation](docs/README.md) · [PHP and Laravel](https://github.com/mpa12/pdf-tables-to-json-php)

## Extract tables

Try the [two-page financial report](docs/examples/sistema.pdf) from the repository root with the CLI installed:

```sh
pdf_extract_tables docs/examples/sistema.pdf
```

**Input** · Part of the cash flow statement on the second page:

![Cash flow rows with a code and amounts for 2021 and 2020](docs/assets/sistema-input.png)

**Output** · Three rows from the fourth table in the [full JSON result](docs/examples/sistema.json):

```json
[
  ["дивидендов", "4114", "21,424,182", "34,414,593"],
  ["прочие поступления", "4119", "798,053", "304,721"],
  ["Платежи – всего", "4120", "(32,659,762)", "(35,761,860)"]
]
```

Each table has a `page` number and a `table` array of rows. Values are strings, including codes and amounts in parentheses. A merged cell appears once, so rows can have different lengths. [Read the JSON format](docs/reference/json-output.md).

> [!NOTE]
> The CLI needs visible cell borders. It does not infer columns from spaces alone. Check important numbers against the original, especially on [scanned pages](docs/examples/README.md#scanned-balance-sheet).

<!-- benchmark:start -->

## Benchmarks

5 default CPU workflows · 35 synthetic PDFs · 33 tables · 405 reference cells · 2026-12-29

| Library | Exact cells ↑ | Exact numbers ↑ | Cold median ↓ | Cold peak ↓ |
| --- | --- | --- | --- | --- |
| pdf-tables-to-json | 79.5% | 79.6% | 525 ms | 179.8 MiB |
| PyMuPDF | 32.6% | 28.3% | 320 ms | 43.7 MiB |
| pdfplumber | 32.3% | 28.3% | 373 ms | 32.9 MiB |
| Camelot | 39.8% | 38.1% | 983 ms | 129.3 MiB |
| PaddleOCR | 43.7% | 61.1% | 5.43 s | 846.9 MiB |

Quality: 37 dev pages. Timing: 10 of those pages (5 repetitions). Host exclusivity was not verified. OCR support varies by workflow.

[Full benchmark and methodology](docs/benchmark/README.md)

<!-- benchmark:end -->

## Use your own PDF

```sh
pdf_extract_tables input.pdf
```

The command writes JSON to stdout without intermediate files. Exit code `0` with `[]` means no tables were exported. Discard stdout on any failure. To disable OCR, use `pdf_extract_tables input.pdf --text-mode native`.

<a id="native-utilities"></a>

## Install the CLI

[Debian 12](docs/getting-started/installation.md#debian-12-amd64) · [Ubuntu 24.04](docs/getting-started/installation.md#ubuntu-2404-amd64) · [Docker](docs/getting-started/installation.md#docker) · [Build from source](docs/getting-started/installation.md#build-and-runtime-requirements)

## Documentation

- [Run the CLI](docs/reference/cli.md) or integrate via the [JSON protocol](docs/reference/json-protocol.md) or [C++](docs/integration/cpp.md).
- [See how extraction works](docs/guides/how-it-works.md), [diagnose a result](docs/guides/visual-debugging.md) or [check the FAQ](docs/faq.md).
- [Develop and test the extractor](docs/development/README.md).
