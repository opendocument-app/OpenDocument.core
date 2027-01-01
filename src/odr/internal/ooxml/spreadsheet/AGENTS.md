# `.xlsx` (Excel)

Reads `xl/workbook.xml`, its sheets, shared strings and drawings into the
element model, one table per sheet, edits and saves. Shared OOXML mechanics
are in [`../AGENTS.md`](../AGENTS.md); the editing design is in
[`docs/design/spreadsheet-editing.md`](../../../../../docs/design/spreadsheet-editing.md).

## Decisions and quirks

**Relationships resolve per part**: a fresh `ParseContext` per sheet and per
drawing, since a target is relative to its referencing part. Sheet order is
the order of `<sheet>` in `workbook.xml`. Styles come from the part the
workbook relationships name, not a fixed `xl/styles.xml`; a workbook without
one gets an empty part, saved with its relationship and content type.

**Cells live off-tree in a position map**, as in `oldms/spreadsheet`: a cell
has a parent but no siblings and is reached through the sheet. Omitted row
and cell coordinates follow the previous entry; parsing writes them into the
DOM so edits and saves use the same positions. Merged ranges become the
anchor's span and covered flags at parse time, so only stated cells carry
them; a write to an unstated position reads `mergeCells` again.

**Shared formulas** ([ECMA-376] 18.3.1.40) state the expression on the master
only. A member reads the master's expression shifted by the offset between
the cells, with `#REF!` where that leaves the grid.

**Theme colour slots count `lt1`, `dk1`, `lt2`, `dk2` first**, not in
`a:clrScheme` order. Fill is applied regardless of `applyFill`; font, border
and alignment are gated by their `apply*` flag.

**Borders use the nearest css pattern.** Hair, thin, medium and thick are 0.25,
0.75, 1.5 and 2.25 pt, double is 2.25 pt overall. These are rendering widths;
OOXML states none. Dash-dot variants become `dashed` at their weight.

**A written string goes inline** (`t="inlineStr"`), never into
`sharedStrings.xml`, because every cell indexing that entry would change with
it. A covered cell, a formula cell, an error value, or a date/time without a
finite number throws `UnsupportedOperation`. Dates and times write serials
and get a default date/time format where the current one is numeric.

**A cell style is a new `xf`, never an edit of the one the cell names**,
because other cells share it. It starts from the cell's `s`, else its row's
(with `customFormat`), else its column's, and reuses an equal `font`, `fill`
or `xf` where one exists. A `font` keeps the `CT_Font` child order.

**Sheets**: a new sheet takes the first free part name and `rId`, and
`sheetId` max + 1 ([ECMA-376] 18.2.19). `definedName/@localSheetId`,
`workbookView/@activeTab` and `@firstSheet` count by position and are
renumbered on insert, remove and move. A removed sheet stays parsed for
restore and is left out of the saved package; references to it become
`#REF!` in the saved copies unless a sheet of the same name took its place. A
move rewrites no formula: references name sheets. `docProps/app.xml` titles
are not updated; no reader checks them.

**Save** writes every worksheet, `workbook.xml` and the cached parts, and
byte-copies the rest. pugixml does not parse the XML declaration, so save
writes one. Every save sets `calcPr/@fullCalcOnLoad` ([ECMA-376] 18.2.2) so
the reader recomputes what the evaluator cannot.

**A drawing is placed by the cell its anchor names** (`Frame::anchor_cell`), and
its offset counts from there. The page sizes columns and rows by its own rules,
so only the renderer knows where a cell is (`CellCorners` in `html/sheet.cpp`).
A `xdr:twoCellAnchor` keeps the size its `a:xfrm` states, so a picture is not
distorted by the page's columns, and else spans its cells at Excel's sizes. An
`xdr:absoluteAnchor` counts from A1.

## Features

- [x] sheets: columns, rows, cells, dimensions, shared and inline strings,
  merged cells, images and freeforms (`xdr:oneCellAnchor`,
  `xdr:twoCellAnchor`, `xdr:absoluteAnchor`)
- [x] values: number, string, boolean, error, date; formulas as text, shared
  formulas; recalculation of supported formulas (others keep the cached
  result); number formats including dates and times
- [x] style: font family, size, bold, italic, underline, strike, colour; fill
  with theme colours and tint; borders; horizontal and vertical alignment,
  rotation
- [x] edit: cell values (number, string, boolean, date, time, cleared),
  unstated cells, cell/row/column styles, insert and delete rows and columns
  with reference updates, insert/remove/move sheets
- [x] save, with or without a password

## Open work

- Array formulas and unsupported functions keep their cached results.
- Writes to covered or formula cells and error values; `text_set_content`
  throws.
- `cellStyleXfs` inheritance; `protection` is read and dropped;
  superscript and subscript; diagonal borders.
- Hyperlinks (`link_href` is empty) and comments are not modelled.
  Comments move with row and column edits.
- Preset shapes, the text and the theme colours of a freeform.
