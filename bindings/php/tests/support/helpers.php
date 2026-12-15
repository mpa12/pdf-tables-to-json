<?php

declare(strict_types=1);

use Mpa12\PdfTablesToJson\Exception\OperationException;
use Mpa12\PdfTablesToJson\PdfTablesToJson;
use Mpa12\PdfTablesToJson\Workspace;

final class SkippedTest extends RuntimeException {}

function check(bool $condition, string $message): void
{
    if (! $condition) {
        throw new RuntimeException($message);
    }
}

function same(mixed $expected, mixed $actual, string $message): void
{
    check($expected === $actual, $message.'; expected '.var_export($expected, true).', got '.var_export($actual, true));
}

function raises(string $class, callable $call): Throwable
{
    try {
        $call();
    } catch (Throwable $error) {
        check($error instanceof $class, 'Expected '.$class.', got '.$error::class.': '.$error->getMessage());

        return $error;
    }
    throw new RuntimeException('Expected '.$class.' to be thrown.');
}

function operationError(callable $call, string $code): OperationException
{
    $error = raises(OperationException::class, $call);
    same($code, $error->errorCode, 'Error code');

    return $error;
}

function fixture(string $root, string $mode = 'ok'): array
{
    mkdir($root.'/bin', 0700);
    mkdir($root.'/work', 0700);
    foreach (['process_pdf', 'process_pdf_debug', 'contrast_pdf', 'denoise_pdf', 'rotate_pdf',
        'red_lines_pdf', 'detect_tables_pdf', 'text_layer_pdf', 'tables_to_json', 'extract_codes'] as $binary) {
        check(copy(__DIR__.'/../fixtures/native.php', $root.'/bin/'.$binary), 'Copy fixture');
        check(chmod($root.'/bin/'.$binary, 0700), 'Make fixture executable');
    }
    $input = $root.'/input ; $(no-shell).pdf';
    file_put_contents($input, $mode);

    return [new PdfTablesToJson($root.'/bin', $root.'/work'), $input];
}

function readJson(string $path): array
{
    return json_decode(file_get_contents($path), true, 512, JSON_THROW_ON_ERROR);
}

function linkOrSkip(string $target, string $link): void
{
    if (! function_exists('symlink') || ! @symlink($target, $link)) {
        throw new SkippedTest('Filesystem symlinks are unavailable.');
    }
}

/** Each case owns a fresh directory, including failed and skipped cases. */
function runTests(array $cases): void
{
    $passed = $failed = $skipped = 0;
    foreach ($cases as $name => $case) {
        $root = sys_get_temp_dir().'/pdf-tools tests '.bin2hex(random_bytes(8));
        $failure = null;
        $skip = null;
        try {
            check(mkdir($root, 0700), 'Create test directory');
            $case($root);
        } catch (SkippedTest $error) {
            $skip = $error->getMessage();
        } catch (Throwable $error) {
            $failure = $error;
        } finally {
            try {
                Workspace::remove($root);
            } catch (Throwable $error) {
                $failure = new RuntimeException('Cleanup failed: '.$error->getMessage(), 0, $failure ?? $error);
            }
        }
        if ($failure !== null) {
            $failed++;
            fwrite(STDERR, "FAIL {$name}: {$failure->getMessage()}\n");
        } elseif ($skip !== null) {
            $skipped++;
            fwrite(STDOUT, "SKIP {$name}: {$skip}\n");
        } else {
            $passed++;
            fwrite(STDOUT, "PASS {$name}\n");
        }
    }
    fwrite(STDOUT, "Results: {$passed} passed, {$failed} failed, {$skipped} skipped\n");
    exit($failed === 0 ? 0 : 1);
}
