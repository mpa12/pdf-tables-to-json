# pdf-tables-to-json

C++ library and CLI for extracting ruled tables from PDFs into JSON, including scanned documents. Supports Russian and English OCR, parallel page processing, and a [PHP/Laravel binding](https://github.com/mpa12/pdf-tables-to-json-php).

## Installation

### Native utilities

For **Ubuntu 24.04 amd64**, download and unpack the `.deb` package from the project's **Debian package** GitHub Actions artifact, or from a release if available, then install it:

```bash
sudo apt install ./pdf-tables-to-json_0.1.0_amd64.deb
```

Use the filename of the downloaded version. `apt` installs system dependencies and Russian/English OCR models; utilities are installed in `/usr/bin`. For other systems, see [building from source](docs/1_build_and_usage.md#build-and-runtime-requirements).

## Usage

Extract tables from a PDF:

```bash
process_pdf documents/input.pdf > result.json
```

Outputs a JSON array (`[]` if no tables are found), without intermediate files. Input paths must be relative. Check the exit status: shell redirection overwrites `result.json` even if processing fails.

## Documentation

- [Build, installation, CLI usage, and development](docs/1_build_and_usage.md)
- [Debian packages](docs/11_packaging.md)
- [Contributing](docs/10_contributing.md)
- [PHP/Laravel binding](https://github.com/mpa12/pdf-tables-to-json-php) · [CLI JSON protocol](docs/3_cli_json_protocol.md)
- [Architecture and algorithms](docs/0_start_here.md) · [JSON output format](docs/9_table_export.md)
