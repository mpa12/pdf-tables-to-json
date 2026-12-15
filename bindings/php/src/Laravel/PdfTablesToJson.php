<?php

declare(strict_types=1);

namespace Mpa12\PdfTablesToJson\Laravel;

use Illuminate\Support\Facades\Facade;

/** @mixin \Mpa12\PdfTablesToJson\PdfTablesToJson */
final class PdfTablesToJson extends Facade
{
    protected static function getFacadeAccessor(): string
    {
        return \Mpa12\PdfTablesToJson\PdfTablesToJson::class;
    }
}
