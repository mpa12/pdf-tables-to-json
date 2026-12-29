# Developing pdf-tables-to-json

**English** · [Русский](../ru/development/README.md)

[User documentation](../README.md) · [Contributing](contributing.md) · [Test suite](../../tests/README.md)

## Before changing the extractor

1. Check the public [CLI](../reference/cli.md), [output](../reference/json-output.md) and [protocol](../reference/json-protocol.md) contracts.
2. Find the relevant module in the [architecture guide](architecture.md). For grid selection and OCR retries, see [algorithms](algorithms.md). The [design decisions](decisions/README.md) explain the trade-offs.
3. Follow the [formatting](contributing.md#formatting) and [build and test](contributing.md#build-and-test) instructions. See [packaging](packaging.md) for Debian and Ubuntu releases.

## Checking a change

| Question | Guide |
|---|---|
| Where did this cell change? | [Visual debugging](../guides/visual-debugging.md) · [Debug report](../reference/debug-report.md) |
| Did we detect more tables or just more cells? | [Quality checks](quality.md) · [Measurement fields](measurement.md) |
| Did extraction get faster? | [Performance checks](performance.md) |

## Past experiments

These reports describe particular builds and inputs, not accuracy guarantees. Use the procedures above for new measurements.

- [Office documents](experiments/office.md) and [grid detection](experiments/grid.md)
- [Border removal](experiments/borders.md) and [table orientation](experiments/orientation.md)
- [Borderless and vector alternatives](experiments/alternatives.md)
- [Performance comparisons](experiments/performance.md)
