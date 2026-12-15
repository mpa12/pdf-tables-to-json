<?php

declare(strict_types=1);

namespace Mpa12\PdfTablesToJson;

final class OperationResult implements \JsonSerializable
{
    /** @internal Results are created by PdfTablesToJson. */
    public function __construct(
        private readonly string $workspace,
        private readonly ?array $resultData,
        private readonly array $resultArtifacts,
        private readonly ?bool $tables,
    ) {}

    public function data(): array
    {
        return $this->resultData ?? [];
    }

    /** @return array<string, string> */
    public function artifacts(): array
    {
        return $this->resultArtifacts;
    }

    public function hasTables(): ?bool
    {
        return $this->tables;
    }

    public function outputPath(): ?string
    {
        return $this->resultArtifacts['output'] ?? null;
    }

    public function workspaceDirectory(): string
    {
        return $this->workspace;
    }

    public function toArray(): array
    {
        $result = ['protocolVersion' => 1, 'status' => 'ok'];
        if ($this->resultData !== null) {
            $result['data'] = $this->resultData;
        }
        $result['artifacts'] = $this->resultArtifacts;
        if ($this->tables !== null) {
            $result['hasTables'] = $this->tables;
        }

        return $result;
    }

    public function jsonSerialize(): array
    {
        $result = $this->toArray();
        $result['artifacts'] = (object) $this->resultArtifacts;

        return $result;
    }

    public function toJson(int $flags = 0): string
    {
        return json_encode($this, $flags | JSON_THROW_ON_ERROR);
    }

    /** Explicit and idempotent. Never removes a caller-supplied output. */
    public function cleanup(): void
    {
        Workspace::remove($this->workspace);
    }
}
