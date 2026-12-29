# Extract your first table

**English** · [Русский](../ru/getting-started/quickstart.md)

[Installation](installation.md) · [Sample PDFs](../examples/README.md) · [CLI reference](../reference/cli.md)

## Run the extractor

[Install the CLI](installation.md) and download [sistema.pdf](../examples/sistema.pdf). In the directory where you saved it, run:

```sh
pdf_extract_tables sistema.pdf
```

From the repository root, use `docs/examples/sistema.pdf` instead. For the same example without a local installation, follow the [Docker instructions](installation.md#docker).

## Read the result

The command prints an array of four tables. Here is the **first object**, the small box of codes at the top of the first page:

```json
{
  "page": 1,
  "table": [
    ["Коды"],
    ["0710004"],
    ["31", "12", "2021"],
    ["27987276"],
    ["7703104630"],
    ["64.99.1"],
    ["12247", "16"],
    ["384"]
  ]
}
```

The form code keeps its leading zero. The date has three cells, while the heading has only one. The second object also has `"page": 1` because the statement below the codes is a separate table. [Compare the complete result](../examples/sistema.json).

## Save the JSON

```sh
pdf_extract_tables sistema.pdf > tables.json
```

> [!WARNING]
> Use a new filename. The shell clears an existing file before extraction starts. Check the exit status immediately (`printf '%s\n' "$?"` in Bash). Keep the result only if the status is `0`.

## Try a scan

Download [railways.pdf](../examples/railways.pdf) and run `pdf_extract_tables railways.pdf`. The default `auto` mode reads scanned text with optical character recognition (OCR). Adding `--text-mode native` disables OCR and leaves the cells of this scan empty. [Compare both modes](../examples/README.md#scanned-balance-sheet).

Next: [Understand empty cells and page numbers](../reference/json-output.md) · [Call from another program](../reference/cli.md#call-from-another-program) · [Diagnose a result](../guides/visual-debugging.md)
