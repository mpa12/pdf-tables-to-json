<?php

declare(strict_types=1);

$cases = [];

$cases['result serialization'] = static function (string $root): void {
    [$client, $input] = fixture($root);
    $result = $client->processPdf($input);
    $expected = ['protocolVersion' => 1, 'status' => 'ok', 'data' => [['operation' => 'process_pdf', 'options' => ['workers' => 2]]], 'artifacts' => []];
    same($expected, $result->toArray(), 'Complete array');
    same($expected, json_decode($result->toJson(), true, 512, JSON_THROW_ON_ERROR), 'JSON values');
    check(json_decode($result->toJson())->artifacts instanceof stdClass, 'Empty artifacts serialize as object');
    same($result->toJson(), json_encode($result, JSON_THROW_ON_ERROR), 'JsonSerializable');
    $pdf = $client->detectTablesPdf($input);
    same(['protocolVersion' => 1, 'status' => 'ok', 'artifacts' => ['output' => $pdf->outputPath()], 'hasTables' => true], $pdf->toArray(), 'Absent data stays absent');
    same($pdf->toArray(), json_decode($pdf->toJson(), true, 512, JSON_THROW_ON_ERROR), 'Nonempty artifacts and boolean JSON');
};
$cases['result lifetime and cleanup isolation'] = static function (string $root): void {
    [$client, $input] = fixture($root);
    $a = $client->rotatePdf($input);
    $b = $client->rotatePdf($input);
    $workspace = $a->workspaceDirectory();
    check($workspace !== $b->workspaceDirectory(), 'Unique workspaces');
    same(0700, fileperms($workspace) & 0777, 'Private workspace');
    $a->cleanup();
    $a->cleanup();
    check(! file_exists($workspace), 'Idempotent explicit cleanup');
    check(is_file($b->outputPath()), 'Other result survives');
    $retained = $b->workspaceDirectory();
    unset($b);
    gc_collect_cycles();
    check(is_dir($retained), 'No destructor cleanup');
    $output = $root.'/external.pdf';
    $external = $client->rotatePdf($input, $output);
    $external->cleanup();
    same('%PDF fixture', file_get_contents($output), 'External output survives cleanup');
};
$cases['failure preserves existing output'] = static function (string $root): void {
    [$client, $input] = fixture($root, 'error');
    $output = $root.'/preserved.pdf';
    file_put_contents($output, 'preserve me');
    operationError(fn () => $client->rotatePdf($input, $output), 'fixture_error');
    same('preserve me', file_get_contents($output), 'Existing output preserved');
};

return $cases;
