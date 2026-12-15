<?php

declare(strict_types=1);

use Mpa12\PdfTablesToJson\PdfTablesToJson;

$cases = [];

$cases['timeout cleans workspace'] = static function (string $root): void {
    [, $input] = fixture($root, 'timeout');
    operationError(fn () => (new PdfTablesToJson($root.'/bin', $root.'/work', 0.2))->rotatePdf($input), 'timeout');
    same([], glob($root.'/work/*'), 'Timeout cleanup');
};
$cases['timeout terminates ready descendant'] = static function (string $root): void {
    if (PHP_OS_FAMILY !== 'Linux' || ! function_exists('posix_kill') || ! is_executable('/bin/setsid') || ! is_readable('/proc/self/stat')) {
        throw new SkippedTest('Requires Linux /proc, posix_kill and /bin/setsid.');
    }
    [, $input] = fixture($root, 'descendant');
    $pid = null;
    try {
        operationError(fn () => (new PdfTablesToJson($root.'/bin', $root.'/work', 2))->rotatePdf($input), 'timeout');
        check(is_file($input.'.ready'), 'Worker must signal readiness before timeout');
        $pid = (int) file_get_contents($input.'.ready');
        check($pid > 1, 'Valid worker PID');
        $deadline = microtime(true) + 2;
        do {
            $stat = @file_get_contents('/proc/'.$pid.'/stat');
            // A zombie has terminated, but may await reaping by the container init.
            $terminated = $stat === false || preg_match('/\) [ZX] /', $stat) === 1;
            if ($terminated) {
                break;
            }
            usleep(20000);
        } while (microtime(true) < $deadline);
        check($terminated, 'Ready descendant must be terminated, not merely silent');
        same([], glob($root.'/work/*'), 'Descendant timeout cleanup');
    } finally {
        // Also clean up on a regression, without turning a failed assertion into a pass.
        if ($pid === null && is_file($input.'.ready')) {
            $pid = (int) file_get_contents($input.'.ready');
        }
        if ($pid !== null && $pid > 1) {
            @posix_kill($pid, 9);
        }
    }
};

return $cases;
