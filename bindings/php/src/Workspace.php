<?php

declare(strict_types=1);

namespace Mpa12\PdfTablesToJson;

/** @internal */
final class Workspace
{
    public static function remove(string $directory): void
    {
        if (is_link($directory)) {
            if (! unlink($directory)) {
                throw new \RuntimeException("Cannot remove workspace link: {$directory}");
            }

            return;
        }
        if (! is_dir($directory)) {
            return;
        }
        foreach (new \FilesystemIterator($directory, \FilesystemIterator::SKIP_DOTS) as $entry) {
            $path = $entry->getPathname();
            if ($entry->isDir() && ! $entry->isLink()) {
                self::remove($path);
            } elseif (! unlink($path)) {
                throw new \RuntimeException("Cannot remove workspace file: {$path}");
            }
        }
        if (! rmdir($directory)) {
            throw new \RuntimeException("Cannot remove workspace: {$directory}");
        }
    }

    public static function contains(string $directory, string $path): bool
    {
        return str_starts_with($path, rtrim($directory, DIRECTORY_SEPARATOR).DIRECTORY_SEPARATOR);
    }
}
