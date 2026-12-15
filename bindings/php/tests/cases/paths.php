<?php

declare(strict_types=1);

use Mpa12\PdfTablesToJson\Workspace;

$cases = [];

foreach (['same input', 'workspace', 'symlink'] as $kind) {
    $cases['reject output '.$kind] = static function (string $root) use ($kind): void {
        [$client, $input] = fixture($root);
        $output = match ($kind) {
            'same input' => $input,
            'workspace' => $root.'/work/output.pdf',
            'symlink' => $root.'/output-link.pdf',
        };
        if ($kind === 'symlink') {
            linkOrSkip($input, $output);
        }
        operationError(fn () => $client->rotatePdf($input, $output), 'invalid_argument');
        same('ok', file_get_contents($input), 'Input untouched');
        same([], glob($root.'/work/*'), 'Rejected before workspace creation');
        if ($kind === 'symlink') {
            check(is_link($output), 'Output link untouched');
        }
    };
}
$cases['Workspace removes links without following targets'] = static function (string $root): void {
    mkdir($root.'/target');
    file_put_contents($root.'/target/keep', 'keep');
    mkdir($root.'/workspace');
    mkdir($root.'/workspace/nested');
    file_put_contents($root.'/workspace/nested/remove', 'remove');
    linkOrSkip($root.'/target', $root.'/workspace/directory-link');
    linkOrSkip($root.'/target/keep', $root.'/workspace/file-link');
    linkOrSkip($root.'/missing', $root.'/workspace/dangling-link');
    Workspace::remove($root.'/workspace');
    check(! is_dir($root.'/workspace'), 'Nested workspace removed');
    same('keep', file_get_contents($root.'/target/keep'), 'Nested link target survives');
    linkOrSkip($root.'/target', $root.'/root-link');
    Workspace::remove($root.'/root-link');
    check(! is_link($root.'/root-link'), 'Top-level link removed');
    same('keep', file_get_contents($root.'/target/keep'), 'Top-level link target survives');
};
$cases['reject executable symlink escape'] = static function (string $root): void {
    [$client, $input] = fixture($root);
    unlink($root.'/bin/rotate_pdf');
    linkOrSkip(PHP_BINARY, $root.'/bin/rotate_pdf');
    operationError(fn () => $client->rotatePdf($input), 'execution_failed');
    same([], glob($root.'/work/*'), 'No leaked workspace');
};

return $cases;
