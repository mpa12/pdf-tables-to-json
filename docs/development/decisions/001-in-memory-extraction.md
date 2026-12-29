# 001. Keep extraction in memory

**English** · [Русский](../../ru/development/decisions/001-in-memory-extraction.md)

**Problem.** Running the standalone programs in sequence produces useful intermediate PDFs. But rasterizing a digital invoice discards its original text. Adding an OCR layer and reading it back introduces another opportunity for a digit or its position to change.

**Decision.** Render each source page once and keep the selected grid, image and word boxes in the same frame. Read original words from the document, not a rewritten PDF. Use the same trace for positional and protocol debug runs.

**Trade-off.** The fast path does not produce a searchable PDF. Each active worker needs memory for page images, so higher concurrency can cost more memory even when it saves time. Run the standalone tools separately to inspect their output.

**Check.** Compare `20_result.json` with one-worker stdout in the same text mode. See [the trace](../../guides/visual-debugging.md), [ownership rules](../architecture.md#ownership-and-concurrency) and [worker measurements](../experiments/performance.md#results).
