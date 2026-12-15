<?php

declare(strict_types=1);

$cases = [];

foreach (['detectTablesPdf', 'processPdfDebug', 'tablesToJson'] as $method) {
    $cases[$method.' empty result'] = static function (string $root) use ($method): void {
        [$client, $input] = fixture($root, 'empty');
        $result = $client->$method($input);
        same([], $result->data(), 'Empty data');
        same($method === 'tablesToJson' ? null : false, $result->hasTables(), 'Empty table flag');
        same($method === 'processPdfDebug' ? ['contrast', 'denoise', 'rotated'] : [], array_keys($result->artifacts()), 'Exact empty artifact keys');
        same(null, $result->outputPath(), 'No output');
    };
}
foreach (['error', 'malformed', 'version', 'floatversion', 'status', 'arrayartifacts', 'datashape', 'boolshape', 'nullbool', 'relative', 'outside', 'missing', 'noise', 'exitstatus', 'missingdebugdata', 'missingdebugbool'] as $mode) {
    $cases['protocol '.$mode] = static function (string $root) use ($mode): void {
        [$client, $input] = fixture($root, $mode);
        $debug = str_starts_with($mode, 'missingdebug');
        $error = operationError(fn () => $debug ? $client->processPdfDebug($input) : $client->rotatePdf($input), $mode === 'error' ? 'fixture_error' : 'invalid_response');
        same($debug ? 'process_pdf_debug' : 'rotate_pdf', $error->operation, 'Operation diagnostic');
        same('fixture diagnostic', $error->stderr, 'Stderr diagnostic');
        check($error->stdout !== '', 'Stdout diagnostic');
        same($mode === 'error' ? 7 : ($mode === 'exitstatus' ? 3 : 0), $error->exitCode, 'Exit diagnostic');
        same([], glob($root.'/work/*'), 'Failure removes workspace');
    };
}

return $cases;
