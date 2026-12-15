<?php

declare(strict_types=1);

namespace Mpa12\PdfTablesToJson;

use Mpa12\PdfTablesToJson\Exception\OperationException;
use Symfony\Component\Process\Exception\ProcessTimedOutException;
use Symfony\Component\Process\Process;

final class PdfTablesToJson
{
    private const OPERATIONS = [
        'process_pdf', 'process_pdf_debug', 'contrast_pdf', 'denoise_pdf', 'rotate_pdf',
        'red_lines_pdf', 'detect_tables_pdf', 'text_layer_pdf', 'tables_to_json', 'extract_codes',
    ];

    private readonly string $binaryDirectory;

    private readonly string $workspaceDirectory;

    public function __construct(string $binaryDirectory, string $workspaceDirectory, private readonly float $timeout = 300)
    {
        if (! is_finite($timeout) || $timeout <= 0) {
            throw new \InvalidArgumentException('Timeout must be finite and positive.');
        }
        $this->binaryDirectory = self::directory($binaryDirectory);
        $this->workspaceDirectory = self::directory($workspaceDirectory);
        if (! is_writable($this->workspaceDirectory)) {
            throw new \InvalidArgumentException('Workspace directory must be writable.');
        }
    }

    public function processPdf(string $input, int $workers = 2): OperationResult
    {
        if ($workers < 1 || $workers > 32) {
            throw new \InvalidArgumentException('Workers must be between 1 and 32.');
        }

        return $this->execute('process_pdf', $input, null, ['workers' => $workers]);
    }

    public function processPdfDebug(string $input): OperationResult
    {
        return $this->execute('process_pdf_debug', $input);
    }

    public function contrastPdf(string $input, ?string $output = null, int $threshold = 180): OperationResult
    {
        self::threshold($threshold);

        return $this->execute('contrast_pdf', $input, $output, ['threshold' => $threshold]);
    }

    public function denoisePdf(string $input, ?string $output = null, int $maxArea = 4, int $threshold = 245): OperationResult
    {
        self::threshold($threshold);
        if ($threshold === 0) {
            throw new \InvalidArgumentException('Denoise threshold must be between 1 and 255.');
        }
        if ($maxArea < 1 || $maxArea > 1000) {
            throw new \InvalidArgumentException('maxArea must be between 1 and 1000.');
        }

        return $this->execute('denoise_pdf', $input, $output, ['maxArea' => $maxArea, 'threshold' => $threshold]);
    }

    public function rotatePdf(string $input, ?string $output = null): OperationResult
    {
        return $this->execute('rotate_pdf', $input, $output);
    }

    public function redLinesPdf(string $input, ?string $output = null): OperationResult
    {
        return $this->execute('red_lines_pdf', $input, $output);
    }

    public function detectTablesPdf(string $input, ?string $output = null): OperationResult
    {
        return $this->execute('detect_tables_pdf', $input, $output);
    }

    public function textLayerPdf(string $input, ?string $output = null, string $languages = 'rus+eng'): OperationResult
    {
        if (! preg_match('/\A[A-Za-z0-9_]+(?:\+[A-Za-z0-9_]+)*\z/', $languages)) {
            throw new \InvalidArgumentException('Languages must be OCR identifiers separated by +.');
        }

        return $this->execute('text_layer_pdf', $input, $output, ['languages' => $languages]);
    }

    public function tablesToJson(string $input, ?string $output = null): OperationResult
    {
        return $this->execute('tables_to_json', $input, $output);
    }

    public function extractCodes(string $input, ?string $output = null): OperationResult
    {
        return $this->execute('extract_codes', $input, $output);
    }

    private function execute(string $operation, string $input, ?string $output = null, array $options = []): OperationResult
    {
        $workspace = null;
        $process = null;
        try {
            if (! in_array($operation, self::OPERATIONS, true)) {
                throw new \RuntimeException('Operation is not allowlisted.');
            }
            $binary = realpath($this->binaryDirectory.DIRECTORY_SEPARATOR.$operation);
            if ($binary === false || ! Workspace::contains($this->binaryDirectory, $binary) || ! is_file($binary) || ! is_executable($binary)) {
                throw new \RuntimeException('Allowlisted executable is missing, outside binary directory, or not executable.');
            }
            $input = realpath($input);
            if ($input === false || ! is_file($input) || ! is_readable($input)) {
                throw new \InvalidArgumentException('Input must be an existing readable file.');
            }
            $output = $output === null ? null : $this->output($output);
            if ($output === $input) {
                throw new \InvalidArgumentException('Output must differ from input.');
            }
            $workspace = $this->workspaceDirectory.DIRECTORY_SEPARATOR.'pdf-tools-'.bin2hex(random_bytes(16));
            if (! mkdir($workspace, 0700)) {
                throw new \RuntimeException('Cannot create unique workspace.');
            }
            $request = ['protocolVersion' => 1, 'input' => $input, 'workspace' => $workspace, 'options' => (object) $options];
            if ($output !== null) {
                $request['output'] = $output;
            }
            $requestPath = $workspace.DIRECTORY_SEPARATOR.'request.json';
            $json = json_encode($request, JSON_THROW_ON_ERROR | JSON_UNESCAPED_SLASHES);
            if (file_put_contents($requestPath, $json, LOCK_EX) !== strlen($json)) {
                throw new \RuntimeException('Cannot write request.json.');
            }
            $command = [$binary, '--request-json', $requestPath];
            // util-linux setsid execs the native process in a separate session/group.
            // No --fork: the saved PID must remain the process group ID.
            $grouped = PHP_OS_FAMILY === 'Linux' && function_exists('posix_kill') && is_executable('/bin/setsid');
            if ($grouped) {
                array_unshift($command, '/bin/setsid');
            }
            $process = new Process($command, $workspace, null, null, $this->timeout);
            $process->start();
            $pid = $process->getPid();
            try {
                $exitCode = $process->wait();
            } catch (\Throwable $failure) {
                if ($grouped && $pid !== null) {
                    // Symfony has already stopped the direct child on timeout. Kill
                    // remaining workers before removing the shared workspace.
                    @posix_kill(-$pid, 9);
                }
                throw $failure;
            }
            $response = $this->response($process->getOutput(), $exitCode, $operation, $process);
            $artifacts = get_object_vars($response->artifacts);
            foreach ($artifacts as $name => $path) {
                if (! is_string($path) || ! self::absolute($path) || ! is_file($path) || ! is_readable($path)) {
                    throw new \UnexpectedValueException('Artifact must name an existing readable absolute file.');
                }
                $canonical = realpath($path);
                if ($canonical === false || (! Workspace::contains($workspace, $canonical) && $canonical !== $output)) {
                    throw new \UnexpectedValueException('Artifact is outside its workspace and supplied output.');
                }
                $artifacts[$name] = $canonical;
            }
            $this->validateOperation($operation, $response, $artifacts, $output);
            $data = isset($response->data) ? json_decode(json_encode($response->data, JSON_THROW_ON_ERROR), true, 512, JSON_THROW_ON_ERROR) : null;

            return new OperationResult($workspace, $data, $artifacts, $response->hasTables ?? null);
        } catch (\Throwable $error) {
            $cleanupError = '';
            if ($workspace !== null) {
                try {
                    Workspace::remove($workspace);
                } catch (\Throwable $cleanup) {
                    $cleanupError = ' Cleanup failed: '.$cleanup->getMessage();
                }
            }
            if ($error instanceof OperationException && $cleanupError === '') {
                throw $error;
            }
            $code = $error instanceof OperationException ? $error->errorCode : match (true) {
                $error instanceof ProcessTimedOutException => 'timeout',
                $error instanceof \JsonException, $error instanceof \UnexpectedValueException => 'invalid_response',
                $error instanceof \InvalidArgumentException => 'invalid_argument',
                default => 'execution_failed',
            };
            $stdout = $stderr = '';
            $exitCode = null;
            if ($process !== null) {
                // A failed start may leave Process in the unstarted state, where
                // output getters throw; never mask the original exception.
                try {
                    $stdout = $process->getOutput();
                    $stderr = $process->getErrorOutput();
                    $exitCode = $process->getExitCode();
                } catch (\Throwable) {
                }
            }
            throw new OperationException($operation, $code, $error->getMessage().$cleanupError,
                $stdout, $stderr, $exitCode, $error);
        }
    }

    private function response(string $stdout, int $exitCode, string $operation, Process $process): \stdClass
    {
        $response = json_decode($stdout, false, 512, JSON_THROW_ON_ERROR);
        if (! $response instanceof \stdClass || ($response->protocolVersion ?? null) !== 1 || ! in_array($response->status ?? null, ['ok', 'error'], true)) {
            throw new \UnexpectedValueException('Invalid protocol envelope.');
        }
        if ($response->status === 'error') {
            if ($exitCode === 0 || ! ($response->error ?? null) instanceof \stdClass
                || ! is_string($response->error->code ?? null) || $response->error->code === ''
                || ! is_string($response->error->message ?? null)) {
                throw new \UnexpectedValueException('Invalid error response or exit status.');
            }
            throw new OperationException($operation, $response->error->code, $response->error->message,
                $stdout, $process->getErrorOutput(), $exitCode);
        }
        if ($exitCode !== 0 || ! ($response->artifacts ?? null) instanceof \stdClass
            || (property_exists($response, 'data') && ! is_array($response->data))
            || (property_exists($response, 'hasTables') && ! is_bool($response->hasTables))
            || property_exists($response, 'error')) {
            throw new \UnexpectedValueException('Invalid success response, field types, or exit status.');
        }

        return $response;
    }

    private function validateOperation(string $operation, \stdClass $response, array $artifacts, ?string $output): void
    {
        if (in_array($operation, ['process_pdf', 'tables_to_json', 'extract_codes'], true) && ! isset($response->data)) {
            throw new \UnexpectedValueException('Operation requires a data array.');
        }
        if ($operation === 'detect_tables_pdf') {
            if (! isset($response->hasTables)) {
                throw new \UnexpectedValueException('Detection requires hasTables.');
            }
            if (! $response->hasTables) {
                if ($artifacts !== []) {
                    throw new \UnexpectedValueException('Empty detection must not return artifacts.');
                }

                return;
            }
        }
        if ($operation === 'process_pdf_debug') {
            if (! isset($response->hasTables, $response->data)) {
                throw new \UnexpectedValueException('Debug requires hasTables and data.');
            }
            $empty = $response->hasTables === false;
            $required = $empty ? ['contrast', 'denoise', 'rotated'] : ['contrast', 'denoise', 'rotated', 'detected', 'textLayer', 'json'];
            foreach ($required as $name) {
                if (! isset($artifacts[$name])) {
                    throw new \UnexpectedValueException("Missing debug artifact: {$name}");
                }
            }
            if ($empty && (($response->data ?? null) !== [] || count($artifacts) !== 3)) {
                throw new \UnexpectedValueException('Empty debug detection requires empty data and exactly three preprocessing artifacts.');
            }
        }
        if (in_array($operation, ['contrast_pdf', 'denoise_pdf', 'rotate_pdf', 'red_lines_pdf', 'detect_tables_pdf', 'text_layer_pdf'], true)
            && ! isset($artifacts['output'])) {
            throw new \UnexpectedValueException('PDF operation requires artifacts.output.');
        }
        if ($output !== null && ($artifacts['output'] ?? null) !== $output) {
            throw new \UnexpectedValueException('Supplied output is not returned as artifacts.output.');
        }
    }

    private function output(string $path): string
    {
        if ($path === '' || str_contains($path, "\0") || in_array(basename($path), ['.', '..'], true) || is_link($path)) {
            throw new \InvalidArgumentException('Invalid output path.');
        }
        $parent = self::directory(dirname($path));
        $path = $parent.DIRECTORY_SEPARATOR.basename($path);
        if (! is_writable($parent) || (file_exists($path) && (! is_file($path) || ! is_writable($path)))) {
            throw new \InvalidArgumentException('Output parent must exist and output must be writable.');
        }
        // A supplied output cannot belong to another result that may later be cleaned up.
        if (Workspace::contains($this->workspaceDirectory, $path)) {
            throw new \InvalidArgumentException('Supplied output must be outside the workspace root.');
        }

        return $path;
    }

    private static function directory(string $path): string
    {
        $resolved = realpath($path);
        if ($resolved === false || ! is_dir($resolved)) {
            throw new \InvalidArgumentException("Directory must already exist: {$path}");
        }

        return $resolved;
    }

    private static function threshold(int $threshold): void
    {
        if ($threshold < 0 || $threshold > 255) {
            throw new \InvalidArgumentException('Threshold must be between 0 and 255.');
        }
    }

    private static function absolute(string $path): bool
    {
        return str_starts_with($path, '/') || preg_match('~\A[A-Za-z]:[\\\\/]~', $path) === 1 || str_starts_with($path, '\\\\');
    }
}
