# How a PDF becomes a table

**English** · [Русский](../ru/guides/how-it-works.md)

[Try the sample PDFs](../examples/README.md) · [Inspect your own PDF](visual-debugging.md) · [JSON format](../reference/json-output.md)

Follow the row with code `12150` on page 2 of the [scanned balance sheet](../examples/railways.pdf). The pictures below show the same area of the page, first in the original and then in the debug files. You only need `pdf_extract_tables` to get JSON.

![Original scan with code 12150 and three amounts](../assets/railways-input.png)

## 1. Find the lines

The extractor renders the page in grayscale and separates dark marks from the paper. It looks for straight lines and can correct a slight tilt. In `06_detected_lines.pdf`, red and blue lines mark horizontal and vertical borders. Green dots mark crossings.

![Detected lines and crossings on the scan](../assets/railways-06.png)

## 2. Find the cells

Enclosed rectangles that share borders form a table. In `11_table_cells.pdf`, each fill marks a cell. In the row with `12150`, there is a blank cell on the left, a description, the code and three amounts. The first amount is in `R8C4`: row 8, column 4.

![Colored cells with a separate rectangle around the first amount, 15 062](../assets/railways-11.png)

## 3. Read the text

In `auto` mode, the extractor checks selectable PDF words against visible marks. If it needs OCR, it removes borders from a copy of the image so the recognizer is less likely to read a line as a character. This does not change the original PDF or the detected cells.

![Cleaned scan in 13_cleaned.pdf with most borders removed](../assets/railways-13.png)

In `14_text_source.pdf`, blue marks cells sent to OCR. The label `T1 R8C4` identifies the same amount in the first table on this page.

![Blue OCR regions on the scanned balance sheet](../assets/railways-14.png)

For comparison, the [cash flow statement](../examples/sistema.pdf) has selectable text. The green cells below used PDF words rather than OCR.

![Green PDF text regions on the second table of the cash flow page](../assets/sistema-14.png)

## 4. Write the rows

The extractor lists each detected cell once. Here is the row from the scan in [railways.json](../examples/railways.json):

```json
["", "товары отгруженные", "12150", "15 062", "136 381", "384 435"]
```

The first cell is an empty string. The amount `15 062` is still one string. But look at the last amount: the scan says `584 435` and OCR returned `384 435`. Even when the borders are right, check the digits. A missing divider can also combine two values before OCR even starts. [See a real example a few rows above](visual-debugging.md#two-rows-became-one).
