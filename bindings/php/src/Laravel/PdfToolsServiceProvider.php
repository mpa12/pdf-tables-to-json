<?php

declare(strict_types=1);

namespace Mpa12\PdfTablesToJson\Laravel;

use Illuminate\Support\ServiceProvider;
use Mpa12\PdfTablesToJson\PdfTablesToJson;

final class PdfToolsServiceProvider extends ServiceProvider
{
    public function register(): void
    {
        $this->mergeConfigFrom(__DIR__.'/../../config/pdf-tools.php', 'pdf-tools');
        $this->app->singleton(PdfTablesToJson::class, static function ($app): PdfTablesToJson {
            $config = $app['config']->get('pdf-tools');

            return new PdfTablesToJson(
                $config['binary_directory'],
                $config['workspace_directory'],
                (float) $config['timeout'],
            );
        });
    }

    public function boot(): void
    {
        if ($this->app->runningInConsole()) {
            $this->publishes([
                __DIR__.'/../../config/pdf-tools.php' => $this->app->configPath('pdf-tools.php'),
            ], 'pdf-tools-config');
        }
    }
}
