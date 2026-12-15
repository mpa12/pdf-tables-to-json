# pdf-tables-to-json

C++ library and CLI for extracting ruled tables from PDFs into JSON, including scanned documents. Supports Russian and English OCR, parallel page processing, and a [PHP/Laravel binding](bindings/php/README.md).

## Installation

### Native utilities

For **Ubuntu 24.04 amd64**, download and unpack the `.deb` package from the project's **Debian package** GitHub Actions artifact, or from a release if available, then install it:

```bash
sudo apt install ./pdf-tables-to-json_0.1.0_amd64.deb
```

Use the filename of the downloaded version. `apt` installs system dependencies and Russian/English OCR models; utilities are installed in `/usr/bin`. For other systems, see [building from source](docs/1_build_and_usage.md#build-and-runtime-requirements).

### PHP package

Requires **PHP 8.3+** and Composer. The package is not yet published: obtain this repository and add a local path repository to your application's `composer.json` (adjust the path):

```json
{
  "repositories": [{"type": "path", "url": "../parsing/bindings/php"}],
  "require": {"mpa12/pdf-tables-to-json": "@dev"}
}
```

Merge these entries into the existing configuration, then run:

```bash
composer update mpa12/pdf-tables-to-json
mkdir -p /var/tmp/pdf-tools
```

The workspace must be writable by the PHP process and outside the public web directory. Composer does not install the native utilities; install them separately as above.

## Usage

Extract tables from a PDF:

```bash
process_pdf documents/input.pdf > result.json
```

Outputs a JSON array (`[]` if no tables are found), without intermediate files. Input paths must be relative. Check the exit status: shell redirection overwrites `result.json` even if processing fails.

### PHP / Laravel

With the native utilities and PHP package installed:

```php
use Mpa12\PdfTablesToJson\PdfTablesToJson;

$pdf = new PdfTablesToJson('/usr/bin', '/var/tmp/pdf-tools');
$result = $pdf->processPdf('/data/input.pdf');
try {
    $tables = $result->data();
} finally {
    $result->cleanup();
}
```

See the binding guide for [Laravel integration](bindings/php/README.md#laravel).

## Documentation

- [Build, installation, CLI usage, and development](docs/1_build_and_usage.md)
- [Debian packages](docs/11_packaging.md)
- [Contributing](docs/10_contributing.md)
- [PHP/Laravel binding](bindings/php/README.md) · [CLI JSON protocol](docs/3_cli_json_protocol.md)
- [Architecture and algorithms](docs/0_start_here.md) · [JSON output format](docs/9_table_export.md)
