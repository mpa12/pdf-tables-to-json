# 003. Decide orientation per table

**English** · [Русский](../../ru/development/decisions/003-table-orientation.md)

**Problem.** Two tables on the same page can face different directions. A single rotated heading can also disagree with the rest of an upright table. Straightening a small page tilt does not solve either problem.

**Decision.** In `auto`, look for agreement among cells in each physical table. Use reliable PDF word directions first. If that fails, compare rotated image samples. Do not mix the two vote counts. If the evidence is insufficient, leave the table in place and report an undetermined direction. A probe contributes a vote, never text for export.

**Trade-off.** Probes cost time on scans. In the [recorded comparison](../experiments/performance.md#table-orientation-comparison), the scan slowdown exceeded the target. But a forced turn can move an entire column into the wrong row. Short or symmetric readings such as `808` may not establish a direction at all.

**Check.** On the [orientation fixtures](../experiments/orientation.md#automatic-orientation-results), compare the turns, the upright cell ranges and the final text separately. Keep the original bounds for diagnostics. Recompute the logical ranges in the upright table instead of just swapping row and column indices.
