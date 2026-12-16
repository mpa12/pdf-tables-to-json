# pdf-tables-to-json

This C++ library and CLI turn PDF tables with visible borders into JSON. They process pages in parallel and read Russian and English text from scans using OCR. A [PHP/Laravel binding](https://github.com/mpa12/pdf-tables-to-json-php) is also available.

## Installation

### Native utilities

On **Ubuntu 24.04 amd64**, use `curl` to install the latest GitHub release:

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

The release must include the package and `SHA256SUMS`. The URL above does not work for GitHub Actions artifacts.

To install a specific version, replace `releases/latest/download` with `releases/download/v0.1.0` or another published tag that includes both files. If a release changes between downloads, the checksum may fail. Retry or use a specific tag. The checksum checks the file, not the publisher’s identity.

`apt` installs the tools in `/usr/bin`, along with their dependencies and the Russian and English OCR models. To update, repeat the installation. `apt upgrade` won’t update these tools because this method adds no APT repository.

Alternatively, download and unpack the **Debian package** GitHub Actions artifact, then run `sudo apt install ./pdf-tables-to-json_ubuntu-24.04_amd64.deb`. For other systems, see [building from source](docs/1_build_and_usage.md#build-and-runtime-requirements).

## Usage

Extract tables from a PDF:

```bash
process_pdf documents/input.pdf > result.json
```

Use a relative input path. The command prints a JSON array, or `[]` if it finds no tables. It creates no intermediate files.

**Check the exit status.** The shell overwrites `result.json` even if the command fails.

## Documentation

- [Build, installation, CLI usage, and development](docs/1_build_and_usage.md)
- [Debian packages](docs/11_packaging.md)
- [Contributing](docs/10_contributing.md)
- [PHP/Laravel binding](https://github.com/mpa12/pdf-tables-to-json-php) · [CLI JSON protocol](docs/3_cli_json_protocol.md)
- [Architecture and algorithms](docs/0_start_here.md) · [JSON output format](docs/9_table_export.md)
