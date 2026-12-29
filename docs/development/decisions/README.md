# Design decisions

**English** · [Русский](../../ru/development/decisions/README.md)

[Architecture](../architecture.md) describes the current pipeline. These records explain trade-offs that matter when changing it. They summarize existing behavior, not proposals for new features.

| Decision | Why it matters |
|---|---|
| [001. Keep extraction in memory](001-in-memory-extraction.md) | Intermediate PDFs can lose information and change the result. |
| [002. Read the cell, do not predict its value](002-text-evidence.md) | A plausible correction can silently change a code or amount. |
| [003. Decide orientation per table](003-table-orientation.md) | Tables on one page can face different directions. |
| [004. Keep the table array separate from the trace](004-output-identity.md) | Page numbers and cell positions serve different purposes in each format. |

When a decision changes, record the reason, alternatives and consequences. Link to the test or [measurement](../quality.md) that supports the change. Keep parameter values in the implementation unless they are part of a public contract or a recorded experiment.
