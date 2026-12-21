# AGENTS.md — `internal/csv`

Read the root [`AGENTS.md`](../../../../AGENTS.md) first. This file covers what
csv does differently, and why. Open work is in [`PLAN.md`](PLAN.md).

## Cells are not elements

Csv uses no `ElementRegistry`. A registry costs an entry per cell, and the
renderer asks for at most `spreadsheet_limit` rows of them. So an id is the
coordinate, packed into `ElementIdentifier` as kind, row and column
(`csv_document.cpp`), and the adapter decodes an id instead of looking it up.
`null_element_id` is zero, so no kind may be zero.

A sheet's cells are not reachable by walking: `element_first_child` of a
sheet is null, and cells come from `SheetAdapter::sheet_cell(column, row)`.

The adapter reaches the data only through `CsvDocument::cell` and
`dimensions`. Keep it so; that is the seam a streaming implementation needs.

## Detection rejects; the parser does not

- `probe` is detection. It scores a bounded sample and may say "not a csv",
  with heuristics for an unknown file: at least two columns, and no dangling
  quote in a complete file.
- `RecordReader` is parsing. Given a separator it is total: ragged rows, one
  column, an empty file and a truncated quoted field all read as some csv.

So a one-column csv is legitimate when the separator is given. `NoCsvFile` is
a detection failure only. An incoherent dialect, such as a separator equal to
the quote, throws `std::invalid_argument`. An unset `CsvOptions` field is
detected, and `CsvFile::options()` returns every field resolved, so a caller
can show what was detected and offer an override.

## Value types are decided per column

A column is numeric (right-aligned) only if every value below the header
passes `is_number`; the header names its column, so it is left out. The
grammar is strict: a leading zero and a thousands separator both reject,
because `007` is an identifier and `1,234` depends on the locale. Dates are
never guessed. Quoting carries no type information.

## A save writes the cells, not the bytes

A save writes every row from its fields, quoted only where RFC 4180 needs it,
as UTF-8. A byte order mark leads it unless the source was UTF-8 without one,
because Excel reads a csv without one as the system's code page. The line end
and the `sep=` line follow the source. A cell states no style, so the editable
page says `data-odr-sheet-styles="false"`.

## A csv holds a text file and also loads as a document

A csv is `FileCategory::text` with `DocumentType::spreadsheet`, so
`is_text_file()` and `is_document_file()` are both false. `CsvFile` hands out
the `TextFile` and the document, two views of the same bytes. Opening the file
as `FileType::text_file` is the escape hatch when detection was wrong.

Cell text is UTF-8, because every binding treats `Text::content()` as UTF-8.
An encoding `internal/encoding` cannot decode has no document, while the text
view stays open to it.
