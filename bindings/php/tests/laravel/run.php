<?php

declare(strict_types=1);

require __DIR__.'/../bootstrap.php';

use Illuminate\Config\Repository;
use Illuminate\Foundation\Application;
use Illuminate\Support\Facades\Facade;
use Mpa12\PdfTablesToJson\Laravel\PdfTablesToJson as PdfFacade;
use Mpa12\PdfTablesToJson\Laravel\PdfToolsServiceProvider;
use Mpa12\PdfTablesToJson\PdfTablesToJson;

runTests([
    'Laravel configured singleton and Facade' => static function (string $root): void {
        if (! class_exists(Application::class)) {
            throw new SkippedTest('Set PDF_TOOLS_AUTOLOAD to an autoloader containing Laravel to run this optional integration test.');
        }
        [, $input] = fixture($root);
        $previousApp = Application::getInstance();
        $previousFacadeApp = Facade::getFacadeApplication();
        try {
            $app = new Application($root);
            $config = [
                'binary_directory' => $root.'/bin',
                'workspace_directory' => $root.'/work',
                'timeout' => 10,
            ];
            $app->instance('config', new Repository(['pdf-tools' => $config]));
            Facade::clearResolvedInstances();
            Facade::setFacadeApplication($app);
            $provider = new PdfToolsServiceProvider($app);
            $provider->register();
            $provider->boot();
            same($config, $app['config']->get('pdf-tools'), 'Explicit configuration preserved');
            same($app->make(PdfTablesToJson::class), $app->make(PdfTablesToJson::class), 'Singleton binding');
            $result = PdfFacade::processPdf($input, workers: 5);
            same([['operation' => 'process_pdf', 'options' => ['workers' => 5]]], $result->data(), 'Facade forwards arguments and returns data');
            same($root.'/work', dirname($result->workspaceDirectory()), 'Configured workspace used');
            $workspace = $result->workspaceDirectory();
            $result->cleanup();
            check(! is_dir($workspace), 'Facade result cleanup');
        } finally {
            Facade::clearResolvedInstances();
            Facade::setFacadeApplication($previousFacadeApp);
            Application::setInstance($previousApp);
        }
    },
]);
