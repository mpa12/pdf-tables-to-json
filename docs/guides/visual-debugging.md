# Diagnose an extraction result

**English** · [Русский](../ru/guides/visual-debugging.md)

[Start here](../getting-started/quickstart.md) · [Output format](../reference/json-output.md#output-contract) · [Debug report](../reference/debug-report.md#debug-report)

Use a **private working directory**. The trace includes page images and discarded readings. Put `input.pdf` there and run the installed command with a relative path:

```sh
pdf_extract_tables_debug input.pdf
```

Check the exit code first. On success, open `output/debug/input/19_final_result.pdf` next to the original. Find the first place the two disagree, then work backwards:

| Symptom | What to check |
|---|---|
| No table, or an extra table | In `report.json`, find `sourcePage` and `status`. Compare the lines in 06 and 07 with the outlines in 08. A closed frame can pass selection without yielding useful cells. |
| Two cells became one | Look at 11. If the divider is missing, compare 02 and 03 with 06. OCR cannot split a cell after the grid is set. |
| Values are in the wrong column | Check spans in 09–11 and `exportPosition` in the report. A merged cell can shift array positions. |
| Table is sideways | Check the votes in 15 and the table's `orientation` in the report. A small or symmetric table may not have enough evidence. Use `auto` for orientation checks. |
| A sign or digit is missing | Compare the original with 12 and 13. Check 14 to see whether the value came from PDF text or OCR. For OCR, compare the first reading in 16 with retries in 18. |
| A scan gives only empty strings | Check `textMode`. Run without `--text-mode native` in a fresh directory. |

## Two rows became one

To reproduce this example, put [railways.pdf](../examples/railways.pdf) in a fresh directory, run `pdf_extract_tables_debug railways.pdf` and open page 2 of the files in `output/debug/railways/`.

**Original.** The codes `12130` and `12140` have separate descriptions. The first amount is `1 186 461` for one row and `332 701` for the next.

![Two distinct printed rows above code 12150](../assets/railways-input.png)

**Cell view (`11_table_cells.pdf`).** The label `R6C4 2×1` covers both amounts. The extractor treated that region as a single cell spanning two rows. The code column still has two separate cells.

![One colored cell covers two amounts while the code column is split correctly](../assets/railways-11.png)

**Result (`20_result.json`).** These are the two affected rows, with line breaks shown as `\n`:

```json
[
  ["", "затраты в незавершенном производстве\nготовая продукция и товары для перепродажи", "12130", "1 186 461\n332 701", "767 $39\n209 406", "818618"],
  ["", "12140", "340 504"]
]
```

There are two different problems. The amounts ended up together because the grid was wrong **before OCR**. Changing the recognition language cannot separate them. Compare files 06 and 07 with the original divider. The `$` instead of `5` in `767 539` is a text error. Compare the cleaned image in 13 with the OCR readings in 16 and 18.

Do not pad the short row or silently replace characters. Check the original before importing these amounts. See [all trace files](../reference/debug-report.md#trace-files) or [follow a single amount through extraction](how-it-works.md).
