#!/usr/bin/env php
<?php

declare(strict_types=1);

$operation = basename($argv[0]);
if (count($argv) !== 3 || $argv[1] !== '--request-json' || ! str_starts_with($argv[2], '/')) {
    exit(99);
}
$request = json_decode(file_get_contents($argv[2]), true, 512, JSON_THROW_ON_ERROR);
if ($request['protocolVersion'] !== 1 || ! str_starts_with($request['input'], '/') || ! is_dir($request['workspace'])) {
    exit(98);
}
file_put_contents($request['workspace'].'/invocation.json', json_encode([
    'operation' => $operation, 'arguments' => array_slice($argv, 1), 'request' => $request,
], JSON_THROW_ON_ERROR));
$mode = trim(file_get_contents($request['input']));
fwrite(STDERR, 'fixture diagnostic');
if ($mode === 'timeout') {
    sleep(30);
}
if ($mode === 'descendant') {
    // The worker records readiness itself, then remains alive until group termination.
    $worker = proc_open([PHP_BINARY, '-r',
        'file_put_contents($argv[1], (string) getmypid()); while (true) { usleep(100000); }',
        $request['input'].'.ready'],
        [['file', '/dev/null', 'r'], ['file', '/dev/null', 'w'], ['file', '/dev/null', 'w']], $pipes);
    if (! is_resource($worker)) {
        exit(97);
    }
    sleep(30);
}
if ($mode === 'error') {
    echo json_encode(['protocolVersion' => 1, 'status' => 'error', 'error' => ['code' => 'fixture_error', 'message' => 'Failure detail']]);
    exit(7);
}
if ($mode === 'malformed') {
    echo 'not json';
    exit;
}
$response = ['protocolVersion' => 1, 'status' => 'ok', 'artifacts' => (object) []];
if ($operation === 'detect_tables_pdf' && $mode === 'empty') {
    $response['hasTables'] = false;
} elseif ($operation === 'process_pdf_debug') {
    $response['hasTables'] = $mode !== 'empty';
    $response['data'] = [];
    if ($mode === 'missingdebugdata') {
        unset($response['data']);
    }
    if ($mode === 'missingdebugbool') {
        unset($response['hasTables']);
    }
    foreach ($mode === 'empty' ? ['contrast', 'denoise', 'rotated'] : ['contrast', 'denoise', 'rotated', 'detected', 'textLayer', 'json'] as $name) {
        $file = $request['workspace'].'/'.$name;
        file_put_contents($file, $name);
        $response['artifacts']->$name = $file;
    }
} elseif (in_array($operation, ['process_pdf', 'tables_to_json', 'extract_codes'], true)) {
    $response['data'] = $mode === 'empty' ? [] : [['operation' => $operation, 'options' => $request['options']]];
    if (isset($request['output'])) {
        file_put_contents($request['output'], json_encode($response['data']));
        $response['artifacts']->output = $request['output'];
    }
} else {
    $file = $request['output'] ?? $request['workspace'].'/result file.pdf';
    file_put_contents($file, '%PDF fixture');
    $response['artifacts']->output = $file;
    if ($operation === 'detect_tables_pdf') {
        $response['hasTables'] = true;
    }
}
switch ($mode) {
    case 'version': $response['protocolVersion'] = 2;
        break;
    case 'floatversion': $response['protocolVersion'] = 1.5;
        break;
    case 'status': $response['status'] = 'unknown';
        break;
    case 'arrayartifacts': $response['artifacts'] = [];
        break;
    case 'datashape': $response['data'] = (object) [];
        break;
    case 'boolshape': $response['hasTables'] = 0;
        break;
    case 'nullbool': $response['hasTables'] = null;
        break;
    case 'relative': $response['artifacts'] = (object) ['output' => 'relative.pdf'];
        break;
    case 'outside': $response['artifacts'] = (object) ['output' => $request['input']];
        break;
    case 'missing': $response['artifacts'] = (object) [];
        break;
}
echo json_encode($response, JSON_THROW_ON_ERROR);
if ($mode === 'noise') {
    echo "\nlogging noise";
}
if ($mode === 'exitstatus') {
    exit(3);
}
