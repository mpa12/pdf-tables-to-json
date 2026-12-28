# 001. Keep extraction in memory

**Problem.** Running the standalone programs in sequence produces useful intermediate PDFs. But rasterizing a digital invoice discards its original text. Adding an OCR layer and reading it back introduces another opportunity for a digit or its position to change.

**Decision.** Render each source page once and keep the selected grid, image and word boxes in the same frame. Read original words from the document, not a rewritten PDF. Let detailed debug observe this path. Keep the separate six-command pipeline for `--legacy` and protocol v1 debug.

**Trade-off.** The fast path does not produce a searchable PDF. Each active worker needs memory for page images, so higher concurrency can cost more memory even when it saves time. A legacy run is useful for inspecting individual tools but is not a reference for exact fast output.

**Check.** Compare `20_result.json` with one-worker stdout in the same text mode. See [the trace](../debugging.md), [ownership rules](../2_architecture.md#ownership-and-concurrency) and [worker measurements](../experiments/performance.md#results).
