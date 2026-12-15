<?php

declare(strict_types=1);

$autoload = getenv('PDF_TOOLS_AUTOLOAD') ?: dirname(__DIR__, 4).'/backend/vendor/autoload.php';
require $autoload;
spl_autoload_register(static function (string $class): void {
    if (str_starts_with($class, 'Mpa12\\PdfTablesToJson\\')) {
        require __DIR__.'/../src/'.str_replace('\\', '/', substr($class, strlen('Mpa12\\PdfTablesToJson\\'))).'.php';
    }
});

$root = sys_get_temp_dir().'/pdf-laravel-'.bin2hex(random_bytes(8));
mkdir($root, 0700);
mkdir($root.'/bin');
mkdir($root.'/work');
try {
    copy(__DIR__.'/fixtures/native.php', $root.'/bin/process_pdf');
    chmod($root.'/bin/process_pdf', 0700);
    file_put_contents($root.'/input.pdf', 'ok');
    $app = new Illuminate\Foundation\Application($root);
    $app->instance('config', new Illuminate\Config\Repository(['pdf-tools' => [
        'binary_directory' => $root.'/bin',
        'workspace_directory' => $root.'/work',
        'timeout' => 10,
    ]]));
    Illuminate\Support\Facades\Facade::setFacadeApplication($app);
    $provider = new Mpa12\PdfTablesToJson\Laravel\PdfToolsServiceProvider($app);
    $provider->register();
    $provider->boot();
    $result = Mpa12\PdfTablesToJson\Laravel\PdfTablesToJson::processPdf($root.'/input.pdf');
    if (!is_array($result->data()) || !is_dir($result->workspaceDirectory())) {
        throw new RuntimeException('Facade failed to return operation result.');
    }
    if ($app->make(Mpa12\PdfTablesToJson\PdfTablesToJson::class) !== $app->make(Mpa12\PdfTablesToJson\PdfTablesToJson::class)) {
        throw new RuntimeException('Service is not a singleton.');
    }
    $result->cleanup();
    print "PASS Laravel provider, configuration, singleton and static Facade call\n";
} finally {
    Illuminate\Support\Facades\Facade::clearResolvedInstances();
    Illuminate\Support\Facades\Facade::setFacadeApplication(null);
    Mpa12\PdfTablesToJson\Workspace::remove($root);
}
