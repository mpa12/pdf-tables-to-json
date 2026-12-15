<?php

declare(strict_types=1);

$autoload = getenv('PDF_TOOLS_AUTOLOAD') ?: __DIR__.'/../vendor/autoload.php';
if (!is_file($autoload)) { $autoload = dirname(__DIR__, 4).'/backend/vendor/autoload.php'; }
if (!is_file($autoload)) { throw new RuntimeException('Set PDF_TOOLS_AUTOLOAD to a Composer autoloader containing symfony/process.'); }
require $autoload;
spl_autoload_register(static function (string $class): void {
    if (str_starts_with($class, 'Mpa12\\PdfTablesToJson\\')) {
        require __DIR__.'/../src/'.str_replace('\\', '/', substr($class, strlen('Mpa12\\PdfTablesToJson\\'))).'.php';
    }
});

use Mpa12\PdfTablesToJson\Exception\OperationException;
use Mpa12\PdfTablesToJson\PdfTablesToJson;
use Mpa12\PdfTablesToJson\Workspace;

$count = 0;
function check(bool $condition, string $message): void {
    global $count;
    ++$count;
    if (!$condition) { throw new RuntimeException($message); }
}
$root = __DIR__.'/tmp '.bin2hex(random_bytes(6));
mkdir($root, 0700);
mkdir($root.'/bin');
mkdir($root.'/work');
$input = $root.'/input ; $(no-shell).pdf';
file_put_contents($input, 'ok');
$map = [
    'processPdf' => 'process_pdf', 'processPdfDebug' => 'process_pdf_debug',
    'contrastPdf' => 'contrast_pdf', 'denoisePdf' => 'denoise_pdf', 'rotatePdf' => 'rotate_pdf',
    'redLinesPdf' => 'red_lines_pdf', 'detectTablesPdf' => 'detect_tables_pdf',
    'textLayerPdf' => 'text_layer_pdf', 'tablesToJson' => 'tables_to_json', 'extractCodes' => 'extract_codes',
];
try {
    foreach ($map as $binary) {
        copy(__DIR__.'/fixtures/native.php', $root.'/bin/'.$binary);
        chmod($root.'/bin/'.$binary, 0700);
    }
    $client = new PdfTablesToJson($root.'/bin', $root.'/work');
    foreach ($map as $method => $binary) {
        $result = $client->$method($input);
        $request = json_decode(file_get_contents($result->workspaceDirectory().'/request.json'), true, 512, JSON_THROW_ON_ERROR);
        check($request['input'] === $input, "$method input");
        check($request['workspace'] === $result->workspaceDirectory(), "$method workspace");
        check($result->toArray()['status'] === 'ok', "$method status");
        check(is_object(json_decode($result->toJson())->artifacts), "$method artifacts serialization");
        if ($method === 'processPdf') { check($request['options']['workers'] === 2, 'default workers'); }
        if ($method === 'contrastPdf') { check($request['options']['threshold'] === 180, 'default contrast'); }
        if ($method === 'denoisePdf') { check($request['options'] === ['maxArea' => 4, 'threshold' => 245], 'default denoise'); }
        if ($method === 'textLayerPdf') { check($request['options']['languages'] === 'rus+eng', 'default languages'); }
        if ($method === 'processPdfDebug') { check(count($result->artifacts()) === 6, 'debug artifact names'); }
        $workspace = $result->workspaceDirectory();
        $result->cleanup();
        $result->cleanup();
        check(!file_exists($workspace), "$method explicit cleanup");
    }
    foreach (['contrastPdf', 'denoisePdf', 'rotatePdf', 'redLinesPdf', 'detectTablesPdf', 'textLayerPdf', 'tablesToJson', 'extractCodes'] as $method) {
        $output = $root.'/supplied '.$method.'.pdf';
        $result = $client->$method($input, $output);
        check($result->outputPath() === $output, "$method output getter");
        $result->cleanup();
        check(is_file($output), "$method supplied output survives");
    }
    $a = $client->rotatePdf($input);
    $b = $client->rotatePdf($input);
    check($a->workspaceDirectory() !== $b->workspaceDirectory(), 'unique workspaces');
    $a->cleanup();
    check(is_file($b->outputPath()), 'cleanup isolation');
    $retained = $b->workspaceDirectory();
    unset($b);
    gc_collect_cycles();
    check(is_dir($retained), 'no destructor cleanup');
    Workspace::remove($retained);
    file_put_contents($input, 'empty');
    $result = $client->detectTablesPdf($input);
    check($result->hasTables() === false && $result->artifacts() === [] && $result->outputPath() === null, 'no tables');
    $result->cleanup();
    $debug = $client->processPdfDebug($input);
    check($debug->hasTables() === false && $debug->data() === [] && count($debug->artifacts()) === 3, 'empty debug early stop');
    $debug->cleanup();
    $result = $client->tablesToJson($input);
    check($result->data() === [], 'empty data');
    $result->cleanup();
    foreach (['error', 'malformed', 'version', 'floatversion', 'status', 'arrayartifacts', 'datashape', 'boolshape', 'nullbool', 'relative', 'outside', 'missing', 'noise', 'exitstatus'] as $mode) {
        file_put_contents($input, $mode);
        try { $client->rotatePdf($input); throw new RuntimeException("Expected error: $mode"); }
        catch (OperationException $error) {
            check($error->operation === 'rotate_pdf', "$mode operation");
            check($error->stderr === 'fixture diagnostic', "$mode stderr");
            check($error->stdout !== '', "$mode stdout");
            check($error->errorCode === ($mode === 'error' ? 'fixture_error' : 'invalid_response'), "$mode code");
        }
        check(glob($root.'/work/*') === [], "$mode failure cleanup");
    }
    file_put_contents($input, 'error');
    $output = $root.'/preserved.pdf';
    file_put_contents($output, 'preserve me');
    try { $client->rotatePdf($input, $output); } catch (OperationException) {}
    check(file_get_contents($output) === 'preserve me', 'failure preserves supplied output');
    file_put_contents($input, 'timeout');
    try { (new PdfTablesToJson($root.'/bin', $root.'/work', 0.1))->rotatePdf($input); throw new RuntimeException('Expected timeout'); }
    catch (OperationException $error) { check($error->errorCode === 'timeout', 'timeout code'); }
    check(glob($root.'/work/*') === [], 'timeout cleanup');
    if (PHP_OS_FAMILY === 'Linux' && function_exists('posix_kill') && is_executable('/bin/setsid')) {
        usleep(1000000);
        check(!file_exists($input.'.descendant'), 'timeout kills descendant group');
    }
    foreach (['missingdebugdata', 'missingdebugbool'] as $mode) {
        file_put_contents($input, $mode);
        try { $client->processPdfDebug($input); throw new RuntimeException('Expected debug protocol rejection'); }
        catch (OperationException $error) { check($error->errorCode === 'invalid_response', $mode); }
    }
    foreach ([fn () => $client->processPdf($input, 0), fn () => $client->processPdf($input, 33), fn () => $client->contrastPdf($input, null, 256), fn () => $client->denoisePdf($input, null, 0), fn () => $client->denoisePdf($input, null, 1001), fn () => $client->denoisePdf($input, null, 4, 0), fn () => $client->textLayerPdf($input, null, 'eng;cmd')] as $invalid) {
        try { $invalid(); throw new RuntimeException('Expected argument error'); }
        catch (InvalidArgumentException) { check(true, 'option validation'); }
    }
    unlink($root.'/bin/rotate_pdf');
    symlink(PHP_BINARY, $root.'/bin/rotate_pdf');
    try { $client->rotatePdf($input); throw new RuntimeException('Expected binary rejection'); }
    catch (OperationException $error) { check($error->errorCode === 'execution_failed', 'binary symlink escape rejected'); }
    check(glob($root.'/work/*') === [], 'no leaked workspace');
    fwrite(STDOUT, "PASS: {$count} checks\n");
} finally {
    Workspace::remove($root);
}
