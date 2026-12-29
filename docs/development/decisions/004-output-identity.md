# 004. Keep the table array separate from the trace

**English** · [Русский](../../ru/development/decisions/004-output-identity.md)

**Problem.** Existing consumers read a list of tables, not a description of the source PDF. A page may be selected but produce no table. A heading can span columns, and the next row may start under a cell from the previous row.

**Decision.** Preserve the [output contract](../../reference/json-output.md#output-contract). Fast extraction counts retained pages, including those that export nothing. Write a physical cell once, without padding. Keep original page numbers, spans and export positions in the private trace. Capture the mapping during export, while physical identities are still available.

**Trade-off.** An empty string represents a real cell, so using it to pad a row would turn an absent position into a value. Array indices cannot recover the source geometry. For example, the first value in a row may belong to column two. Use the [worked trace example](../../reference/debug-report.md#debug-report) instead of guessing.

**Check.** A trace must reproduce the ordinary JSON array and must not add diagnostic fields to the table objects or the v1 response. Keep traces private: they include text that the extractor rejected.
