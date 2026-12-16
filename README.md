# pdf-tables-to-json

C++ library and CLI for extracting ruled tables from PDFs into JSON, including scanned documents. Supports Russian and English OCR, parallel page processing, and a [PHP/Laravel binding](https://github.com/mpa12/pdf-tables-to-json-php).

## Installation

### Native utilities

For **Ubuntu 24.04 amd64**, install the latest published GitHub Release from the terminal (requires `curl`):

```bash
(
  set -eu
  tmp_dir=$(mktemp -d)
  trap 'rm -rf "$tmp_dir"' EXIT
  cd "$tmp_dir"

  base_url="https://github.com/mpa12/pdf-tables-to-json/releases/latest/download"
  package="pdf-tables-to-json_ubuntu-24.04_amd64.deb"

  curl --fail --location --show-error "$base_url/$package" --output "$package"
  curl --fail --location --show-error "$base_url/SHA256SUMS" --output SHA256SUMS
  sha256sum -c SHA256SUMS
  sudo apt install "./$package"
)
```

The release must include both the package and `SHA256SUMS`; Actions artifacts alone are not available at this URL. For a reproducible installation, replace `releases/latest/download` with `releases/download/v0.1.0` (or another published tag with these assets). If a new release is published between the two downloads, checksum verification may fail; retry or pin a tag. Checksums verify download integrity, not publisher identity.

`apt` installs system dependencies and Russian/English OCR models; utilities are installed in `/usr/bin`. To update, run the installation commands again. This does not configure an APT repository, so it does not enable automatic updates through `apt upgrade`.

Alternatively, download and unpack the **Debian package** GitHub Actions artifact, then run `sudo apt install ./pdf-tables-to-json_ubuntu-24.04_amd64.deb`. For other systems, see [building from source](docs/1_build_and_usage.md#build-and-runtime-requirements).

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
