# 002. Read the cell, do not predict its value

**English** · [Русский](../../ru/development/decisions/002-text-evidence.md)

**Problem.** A text layer may contain invisible words or omit a visible sign. Conversely, OCR can misread a perfectly good digital value. A column of numbers is no guarantee that the next cell is a number.

**Decision.** In `auto`, check each cell against the visible marks. Keep reliable PDF words. Where a reading is doubtful, use the image to try again. A column pattern can request a retry, but it cannot write a replacement value. Freeze the evidence from the first readings before retrying so a change cannot influence the next vote.

**Alternatives.** Trusting every word is still available as `native`. OCR on every cell would discard useful original text. A digit whitelist or a rule such as replacing `O` with `0` could remove a currency sign or corrupt an identifier.

**Trade-off.** A plausible but wrong digit can survive. Judge changes against independent labels, not just higher confidence or more consistent columns. The [hidden letter example](../measurement.md#cell-coverage) and [office comparison](../experiments/office.md#release-checks) show both the improvement and the remaining misses.
