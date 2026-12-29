# pdf-tables-to-json

**English** · [Русский](README.ru.md)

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

5 benchmark CPU workflows · 35 synthetic PDFs · 33 tables · 405 reference cells · 2026-12-29

Local pre-release: pdf-tables-to-json 0.7.0 · commit `c6a1d7bf2098` (modified build inputs) · source SHA-256 `71d926debf46`. Other libraries: stable PyPI releases resolved before this run.

| Library | Exact cells ↑ | Exact numbers ↑ | Cold median ↓ | Cold peak ↓ |
| --- | --- | --- | --- | --- |
| pdf-tables-to-json | 79.5% | 79.6% | 547 ms | 181.5 MiB |
| PyMuPDF | 37.5% | 35.4% | 2.78 s | 256.9 MiB |
| pdfplumber | 32.3% | 28.3% | 176 ms | 34.8 MiB |
| Camelot | 39.8% | 38.1% | 682 ms | 138.3 MiB |
| PaddleOCR | 14.8% | 7.1% | 8.22 s | 925.0 MiB |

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
