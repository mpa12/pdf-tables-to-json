# pdf-tables-to-json

[![Line coverage](https://raw.githubusercontent.com/mpa12/pdf-tables-to-json/coverage-badge/coverage.svg)](docs/10_contributing.md#line-coverage)

Extract tables with visible cell borders from PDFs as JSON. The extractor reads selectable text and uses Russian and English OCR for scanned or incomplete cells. The installed tools do not detect borderless tables.

[See a scanned table and its JSON](docs/0_start_here.md#read-the-result) · [Run with Docker](docs/1_build_and_usage.md#docker) · [Diagnose a missing table](docs/debugging.md)

For PHP or Laravel, see the [PHP client](https://github.com/mpa12/pdf-tables-to-json-php).

## Extract tables

After [installing the CLI](#install-the-cli), pass `pdf_extract_tables` an absolute or relative path to your PDF.

**Use a new output filename.** If `result.json` exists, the shell clears it before `pdf_extract_tables` starts.

```bash
pdf_extract_tables documents/input.pdf > result.json
```

Check the exit status before reading `result.json`. In Bash, run `printf '%s\n' "$?"` immediately after `pdf_extract_tables`.

- **Exit code `0`:** The command succeeded. `result.json` contains a JSON array. An empty array (`[]`) means the tool exported no tables.
- **Nonzero exit code:** The command failed. Discard stdout, even if some bytes were written.

For example, a heading that spans two columns appears once. Values stay strings, including leading zeros and blanks:

```json
[{"page": 1, "table": [["Invoice"], ["0012", ""], ["Total", "42.00"]]}]
```

`page` counts retained pages, starting at 1. A closed frame can look like a table. Check critical values against the PDF: neither OCR nor text-layer checks guarantee correct digits.

To read only the PDF text and never run OCR, use `pdf_extract_tables documents/input.pdf --text-mode native`. Image-only cells can return empty strings. Omit the option or use `--text-mode auto` for the default behavior.

`pdf_extract_tables` creates no intermediate files. For automated use, run `OMP_THREAD_LIMIT=1 pdf_extract_tables "/path/to/input.pdf" 2`. See the [direct CLI contract](docs/1_build_and_usage.md#end-to-end-extraction) for thread limits, diagnostics and `--version`.

<a id="native-utilities"></a>

## Install the CLI

Run the command for your distribution to install the latest GitHub release. Each command verifies the package’s SHA-256 checksum before installation. On other systems, see [Build from source](docs/1_build_and_usage.md#build-and-runtime-requirements).

### Debian 12 (amd64)

```bash
(
  set -eu
  tmp_dir=$(mktemp -d)
  trap 'rm -rf "$tmp_dir"' EXIT
  cd "$tmp_dir"

  base_url="https://github.com/mpa12/pdf-tables-to-json/releases/latest/download"
  package="pdf-tables-to-json_debian-12_amd64.deb"

  curl --fail --location --show-error "$base_url/$package" --output "$package"
  curl --fail --location --show-error "$base_url/SHA256SUMS-debian-12" --output SHA256SUMS-debian-12
  sha256sum -c SHA256SUMS-debian-12
  sudo apt install "./$package"
)
```

### Ubuntu 24.04 (amd64)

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

### Installation and updates

On both distributions, `apt` installs the tools in `/usr/bin` and pulls in their dependencies, including Russian and English OCR models.

**To update**, rerun the command for your distribution. It adds no APT repository, so `apt upgrade` won’t update these tools.

**To install a specific version**, replace `releases/latest/download` in `base_url` with `releases/download/<tag>`. Choose a release tag that includes both the package and the checksum file for your distribution.

### If installation fails

- **Checksum mismatch:** A new release may have appeared between downloads. Rerun the script with a specific tag. The checksum verifies file integrity, not the publisher’s identity.
- **Missing release files:** If the package is only available as a GitHub Actions artifact, the release URL won’t work. [Download, verify, and install the artifact for your distribution](docs/11_packaging.md#github-builds-and-distribution).

## Documentation

- [First extraction](docs/0_start_here.md) · [CLI reference](docs/1_build_and_usage.md) · [JSON output](docs/9_pdf_extract_tables_from_text_layer.md)
- [JSON protocol](docs/3_cli_json_protocol.md) · [C++ integration](docs/cpp.md) · [PHP and Laravel](https://github.com/mpa12/pdf-tables-to-json-php)
- [Architecture](docs/2_architecture.md) · [Design decisions](docs/decisions/README.md) · [Contributing](docs/10_contributing.md) · [Debian packages](docs/11_packaging.md)
- [Quality checks](docs/12_quality.md) · [Performance measurements](docs/13_performance.md)
