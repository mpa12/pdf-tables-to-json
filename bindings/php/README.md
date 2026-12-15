# pdf-tables-to-json for PHP

A local Composer library for ten native utilities. Requires PHP ≥8.3 and
`symfony/process: ^7.4 || ^8.0`. When resolving dependencies from this directory,
`config.platform.php=8.3.0` selects the compatible Symfony 7.4 branch.
In an application, Composer uses **the application's** `config.platform`, not
the dependency's setting; Symfony 8 requires PHP ≥8.4. The package has not been published.

## Installation

Add a path repository pointing to this directory and the dependency
`"mpa12/pdf-tables-to-json": "@dev"` to your application's `composer.json`, then run
`composer update mpa12/pdf-tables-to-json`. For production, pin dependency versions
using the application's lock file.

```json
{
  "repositories": [{"type": "path", "url": "../parsing/bindings/php"}],
  "require": {"mpa12/pdf-tables-to-json": "@dev"}
}
```

Binaries and their system dependencies are installed separately. The binary
and workspace directories must already exist; the workspace directory must
be writable by PHP. Do not use a publicly accessible web directory.

```php
use Mpa12\PdfTablesToJson\PdfTablesToJson;
use Mpa12\PdfTablesToJson\Exception\OperationException;

$pdf = new PdfTablesToJson('/opt/pdf-tools/bin', '/var/tmp/pdf-tools', timeout: 300);
try {
    $result = $pdf->processPdf('/data/input.pdf', workers: 2);
    try {
        $tables = $result->data();
        echo $result->toJson(JSON_PRETTY_PRINT | JSON_UNESCAPED_UNICODE);
    } finally {
        $result->cleanup();
    }
} catch (OperationException $e) {
    // operation, errorCode, stdout, stderr, and exitCode are available for diagnostics.
    error_log($e->getMessage()."\n".$e->stderr);
}
```

## API

All methods return `Mpa12\PdfTablesToJson\OperationResult`.

| Method | Parameters after `string $input` |
|---|---|
| `processPdf` | `int $workers = 2` (1–32) |
| `processPdfDebug` | — |
| `contrastPdf` | `?string $output = null, int $threshold = 180` (0–255) |
| `denoisePdf` | `?string $output = null, int $maxArea = 4, int $threshold = 245` (1–1000; 1–255) |
| `rotatePdf` | `?string $output = null` |
| `redLinesPdf` | `?string $output = null` |
| `detectTablesPdf` | `?string $output = null` |
| `textLayerPdf` | `?string $output = null, string $languages = 'rus+eng'` |
| `tablesToJson` | `?string $output = null` |
| `extractCodes` | `?string $output = null` |

`data()` returns tables/codes, or an empty array when no data is available.
`artifacts()` maps names to absolute paths; `outputPath()` returns the
`artifacts.output` path or `null`. `hasTables()` returns `bool|null`:
`null` means the operation did not report this field. `toArray()` and
`toJson()` represent the complete successful protocol response; `toJson()`
preserves an empty `artifacts` value as an object `{}`. `workspaceDirectory()`
returns the result's workspace directory.

For `detectTablesPdf`, finding no tables is a successful result:
`hasTables() === false`, with no artifacts. In this case, `processPdfDebug`
returns empty data and only `contrast`, `denoise`, and `rotated` artifacts;
when tables are found, it also returns `detected`, `textLayer`, and `json`.

```php
$result = $pdf->rotatePdf('/data/input.pdf', '/data/rotated.pdf');
echo $result->outputPath();
$result->cleanup(); // /data/rotated.pdf is preserved
```

## Lifetime and security

Each call creates a separate random workspace directory with permissions 0700.
The result **does not delete files in its destructor**. Call `cleanup()` after
copying or reading the artifacts you need; repeated calls are safe.
On failure, the workspace is removed automatically. A caller-supplied `output`
is never deleted by the library; its parent directory must exist, and the path
must be outside the workspace root. The native utility refuses to overwrite an
existing file (`output_exists`). Publication is atomic and never replaces an
existing path; the filesystem must support hard links. Input and output must differ.

Only `Symfony Process` with an argument array is used, without a shell.
Only the ten fixed binary names within the configured directory are allowed.
Input, output, and request paths are converted to absolute paths. The stdout
response must be a single protocol version 1 JSON document: status, exit code,
field types, required artifacts, and path boundaries are validated.
In JSON, `artifacts` must be an object, not an array; an empty object is
represented as a regular PHP array `[]` when returned by `artifacts()`.
Stderr diagnostics are kept separate from JSON.

On Linux, when `/bin/setsid` and `posix_kill` are available, the process runs
in a separate group; on timeout, the group receives SIGKILL before the workspace
is removed. This covers ordinary workers that inherit the group, but not
processes that leave the group/session themselves. Without these facilities,
Symfony stops the main process; termination of all descendants is not guaranteed.
For strict isolation, run processing in a container/cgroup. Trust the installed
binaries and protect the workspace root against unauthorized writes; the library
is not an executable sandbox.

## Laravel

The core does not depend on Laravel. The package includes an auto-discovered
`PdfToolsServiceProvider` and a Facade. Settings are in `config/pdf-tools.php`;
environment variables are `PDF_TOOLS_BINARY_DIRECTORY`,
`PDF_TOOLS_WORKSPACE_DIRECTORY`, and `PDF_TOOLS_TIMEOUT`.

```php
use Mpa12\PdfTablesToJson\Laravel\PdfTablesToJson;

$result = PdfTablesToJson::processPdf('/data/report.pdf', workers: 2);
try {
    $tables = $result->data();
} finally {
    $result->cleanup();
}
```

Constructor injection is also available: `\Mpa12\PdfTablesToJson\PdfTablesToJson $pdf`.
Create `storage/app/pdf-tools` during deployment, or the configured workspace
directory. The configuration publishing tag is `pdf-tools-config`. Use a queue
for long-running operations; its timeout should exceed the processing timeout.
To test integration with an installed Laravel version, run `composer test:laravel`
(or `php tests/laravel/run.php`). This optional smoke test checks explicit configuration,
singleton resolution, Facade argument forwarding and result cleanup; it does not
assert environment-derived defaults or config publishing. It reports a skip when
Laravel is unavailable. Use `PDF_TOOLS_AUTOLOAD` explicitly if Laravel lives in
another application's Composer dependencies.

## Code style

Install development dependencies and run Laravel Pint from this directory:

```sh
composer install
composer lint     # Check only; exits nonzero on style violations.
composer format   # Apply fixes.
```

`pint.json` selects the Laravel preset. Checks include `src`, `config`, and
`tests`; Composer dependencies in `vendor` are excluded by Pint.

## Testing without PDF dependencies

```sh
php tests/run.php
# Or use an existing application's Composer autoloader:
PDF_TOOLS_AUTOLOAD=/path/to/backend/vendor/autoload.php php tests/run.php
```

Both entrypoints share a bootstrap that uses this package's `vendor/autoload.php`
by default; there is no automatic sibling-application fallback. The explicit
`PDF_TOOLS_AUTOLOAD` override supplies dependencies while tests use this checkout's
source code. No PHPUnit or actual PDF tools are needed.

`tests/run.php` explicitly loads the contract groups in `tests/cases/`: operations
(routing and option validation), protocol (responses and empty results), results
(serialization and lifetime), paths (filesystem safety), and timeout. Each group
returns named cases without running them. Shared helpers live in `tests/support/`;
the executable test double lives in `tests/fixtures/`. The optional Laravel suite
has its own entrypoint at `tests/laravel/run.php`.

The lightweight runner reports each named case, aggregates failures, and exits
nonzero if any case fails. Each case gets its own directory under the system temp
directory, removed in `finally`. Tests cover executable routing, default and custom
options, exact returned data, empty detection, protocol errors, serialization,
output path rejection, symlink-safe cleanup, result lifetime and paths with spaces
and metacharacters. The fixture is a protocol test double, not a test of native PDF
processing or native atomic publication. On Linux with `/proc`, `posix_kill`, and
`/bin/setsid`, the timeout test requires a worker readiness signal and checks that
its PID has terminated (including a zombie awaiting reaping). Unsupported
platform capabilities are reported as explicit skips. Existing dependencies may
be reused through the supplied autoloader without installing anything.
