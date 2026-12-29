# Try two financial reports

**English** · [Русский](../ru/examples/README.md)

[Installation](../getting-started/installation.md) · [JSON format](../reference/json-output.md) · [Visual debugging](../guides/visual-debugging.md)

Each PDF contains two pages from a Russian financial report. The numbers below count from the first PDF page, including the cover, not the printed page labels. Open a file link and use **Download raw file** on GitHub, or run the commands below from the repository root.

| Report | Original pages | Input | Full CLI output |
|---|---|---|---|
| Sistema, 2021 — changes in equity and cash flows | `3.pdf`: 9 and 11 | [sistema.pdf](sistema.pdf) | [sistema.json](sistema.json) |
| Russian Railways, 2011 — balance sheet | `4.pdf`: 5 and 6 | [railways.pdf](railways.pdf) | [railways.json](railways.json) |

The JSON files are the actual output of `pdf_extract_tables` in default mode, not hand-corrected answers. Both runs used the project's Docker environment with Russian and English OCR models. Other builds or OCR models can give different results.

## Selectable text and several tables per page

```sh
pdf_extract_tables docs/examples/sistema.pdf
```

Each page contains a small table of form codes and a larger statement. The output has four objects with `page` values `1, 1, 2, 2`. The first page is landscape and the second is portrait. Here is part of the second page:

![Cash flow statement with four columns and amounts in parentheses](../assets/sistema-input.png)

Find code `4120` in the fourth object. The parentheses and commas belong to the cell strings:

```json
["Платежи – всего", "4120", "(32,659,762)", "(35,761,860)"]
```

All 242 cells used PDF text in this run. `--text-mode native` returned the same array. That does not hold for the next document.

## Scanned balance sheet

```sh
pdf_extract_tables docs/examples/railways.pdf
pdf_extract_tables docs/examples/railways.pdf --text-mode native
```

The balance sheet continues on the next page. Both commands return two tables, not one combined table. The scan has no selectable text, so `native` returns empty strings even where the printed values are clear.

![Scanned rows from the second page, including codes 12150 and 12160](../assets/railways-input.png)

These are two consecutive rows from the second table in `auto` mode:

```json
[
  ["", "товары отгруженные", "12150", "15 062", "136 381", "384 435"],
  ["", "расходы будущих периодов", "12160", "278 329", "557 596", "985 729"]
]
```

> [!WARNING]
> In row `12150`, the scan says `584 435` but OCR returned `384 435`. Just above these rows, the extractor combined parts of rows `12130` and `12140`. The [visual walkthrough](../guides/visual-debugging.md#two-rows-became-one) shows how to tell a grid error from a recognition error.

## Compare your run

On Linux, use a fresh directory so you don't overwrite the examples. `cmp` prints nothing on an exact match. If it reports a difference, compare the affected rows with the PDF before deciding which reading is correct.

```sh
out=$(mktemp -d) &&
  OMP_THREAD_LIMIT=1 pdf_extract_tables docs/examples/sistema.pdf > "$out/sistema.json" &&
  cmp docs/examples/sistema.json "$out/sistema.json"
```

Replace `sistema` with `railways` throughout to check the scan.
