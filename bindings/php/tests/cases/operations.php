<?php

declare(strict_types=1);

$cases = [];

// method, actual executable, positional options, complete expected options, data-producing
$methods = [
    ['processPdf', 'process_pdf', [], ['workers' => 2], true],
    ['processPdfDebug', 'process_pdf_debug', [], [], false],
    ['contrastPdf', 'contrast_pdf', [], ['threshold' => 180], false],
    ['denoisePdf', 'denoise_pdf', [], ['maxArea' => 4, 'threshold' => 245], false],
    ['rotatePdf', 'rotate_pdf', [], [], false],
    ['redLinesPdf', 'red_lines_pdf', [], [], false],
    ['detectTablesPdf', 'detect_tables_pdf', [], [], false],
    ['textLayerPdf', 'text_layer_pdf', [], ['languages' => 'rus+eng'], false],
    ['tablesToJson', 'tables_to_json', [], [], true],
    ['extractCodes', 'extract_codes', [], [], true],
    ['processPdf', 'process_pdf', [7], ['workers' => 7], true],
    ['contrastPdf', 'contrast_pdf', [null, 93], ['threshold' => 93], false],
    ['denoisePdf', 'denoise_pdf', [null, 17, 211], ['maxArea' => 17, 'threshold' => 211], false],
    ['textLayerPdf', 'text_layer_pdf', [null, 'eng+deu'], ['languages' => 'eng+deu'], false],
];
foreach ($methods as [$method, $binary, $arguments, $options, $hasData]) {
    $cases[$method.($arguments === [] ? ' defaults' : ' custom options')] = static function (string $root) use ($method, $binary, $arguments, $options, $hasData): void {
        [$client, $input] = fixture($root);
        $result = $client->$method($input, ...$arguments);
        $workspace = $result->workspaceDirectory();
        $invocation = readJson($workspace.'/invocation.json');
        same($binary, $invocation['operation'], 'Executable actually invoked');
        same(['--request-json', $workspace.'/request.json'], $invocation['arguments'], 'Argument vector');
        same(['protocolVersion' => 1, 'input' => $input, 'workspace' => $workspace, 'options' => $options], $invocation['request'], 'Complete request');
        same($hasData ? [['operation' => $binary, 'options' => $options]] : [], $result->data(), 'Exact returned data');
        same(in_array($method, ['detectTablesPdf', 'processPdfDebug'], true) ? true : null, $result->hasTables(), 'Table flag');
        if ($method === 'processPdfDebug') {
            same(['contrast', 'denoise', 'rotated', 'detected', 'textLayer', 'json'], array_keys($result->artifacts()), 'Exact debug keys');
        }
    };
}
foreach (['contrastPdf', 'denoisePdf', 'rotatePdf', 'redLinesPdf', 'detectTablesPdf', 'textLayerPdf', 'tablesToJson', 'extractCodes'] as $method) {
    $cases[$method.' supplied output'] = static function (string $root) use ($method): void {
        [$client, $input] = fixture($root);
        $output = $root.'/supplied output.pdf';
        $result = $client->$method($input, $output);
        same($output, readJson($result->workspaceDirectory().'/invocation.json')['request']['output'], 'Supplied output forwarded');
        same($output, $result->outputPath(), 'Output getter');
        check(is_file($output), 'Output exists');
    };
}
foreach ([
    'workers low' => ['processPdf', [0]], 'workers high' => ['processPdf', [33]],
    'contrast threshold' => ['contrastPdf', [null, 256]],
    'denoise area low' => ['denoisePdf', [null, 0]], 'denoise area high' => ['denoisePdf', [null, 1001]],
    'denoise threshold' => ['denoisePdf', [null, 4, 0]],
    'languages' => ['textLayerPdf', [null, 'eng;cmd']],
] as $name => [$method, $arguments]) {
    $cases['invalid '.$name] = static function (string $root) use ($method, $arguments): void {
        [$client, $input] = fixture($root);
        raises(InvalidArgumentException::class, fn () => $client->$method($input, ...$arguments));
        same([], glob($root.'/work/*'), 'Validation before execution');
    };
}

return $cases;
