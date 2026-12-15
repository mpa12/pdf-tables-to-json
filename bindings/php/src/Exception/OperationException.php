<?php

declare(strict_types=1);

namespace Mpa12\PdfTablesToJson\Exception;

final class OperationException extends \RuntimeException
{
    public function __construct(
        public readonly string $operation,
        public readonly string $errorCode,
        string $message,
        public readonly string $stdout = '',
        public readonly string $stderr = '',
        public readonly ?int $exitCode = null,
        ?\Throwable $previous = null,
    ) {
        parent::__construct("{$operation} [{$errorCode}]: {$message}", 0, $previous);
    }
}
