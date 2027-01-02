# Spreadsheet editing design

Status: cells edit and save in `.ods`, `.xlsx` and `.csv`, with styles,
number formats, dates, and inserted and deleted rows and columns. Formulas
parse, track their dependents and evaluate; a recalculation and a save write
what the evaluator computes. An editable sheet page computes its formula cells
as the user edits, binds every sheet of a workbook, and extends the grid past
the content.

Related: [editing](editing.md) holds the mode every editor shares,
[document editing](document-editing.md) the document view,
[txt editing](txt-editing.md) the plain-text view,
[single-page layout](single-page-layout.md) one sheet at a time,
[lazy loading](lazy-loading.md) the row chunks,
[collaborative editing](collaborative-editing.md) streaming.
[`odf/AGENTS.md`](../../src/odr/internal/odf/AGENTS.md) and
[`ooxml/spreadsheet/AGENTS.md`](../../src/odr/internal/ooxml/spreadsheet/AGENTS.md)
describe the read side.

## Problem

- **ODS collapses repeats.** One `<table:table-cell
  table:number-columns-repeated="1000"/>` stands for a thousand cells, rows
  repeat the same way, and an empty cell has no element. The cell a user
  types into may not exist as a node.
- **XLSX shares strings.** A `t="s"` cell reads from `sharedStrings.xml`, so
  writing into that text would edit every cell sharing it. A write goes inline
  as `t="inlineStr"`.
- **Formulas.** A cached result goes stale the moment an input changes.
- **The grid is unbounded in practice.** An xlsx sheet has 17 billion cells;
  no page holds them and no browser lays out an element that tall.

## Decisions

### 1. A cell is the unit of editing, addressed by position

`setCell {sheet, column, row, from, value}`, not an element id. `from` is the
value the cell held, the op's inverse.

**Why:** an empty or repeated ODS cell has no element, so an id cannot name
it; a position can, and it is what the file uses. Ids stay the answer for
text, where an insertion point inside a paragraph has no position.

### 2. One op-log envelope

Sheet ops share the version 3 envelope of
[collaborative editing](collaborative-editing.md): `setCell`, the style ops,
and `insertRows` / `deleteRows` / `insertColumns` / `deleteColumns`.

```json
{"op": "setCell", "sheet": 0, "column": 1, "row": 2,
 "from": {"type": "empty"},
 "value": {"type": "number", "number": 12.5, "text": "12.5"}}
```

In the `from` of a style op, `color` and `align` are what the cell states, not
what it shows: a null color is automatic, a null alignment follows the type of
the value. No document stamp is needed: a position means the same against any
decode of the file.

### 3. Editing is a browser mode, not markup

The page carries only what the browser cannot work out: `data-odr-lock` on a
cell that refuses a write, with its reason (`formula` without a page module,
`rich` for content past text and line breaks, `array` for an array formula's
range, as Excel edits no part of one), and `data-odr-editable` on `<body>`.
Every other cell is editable, an empty one included.

The editor is a `textarea` overlay placed over the cell, so the sheet's DOM
stays untouched until the commit. Alt or Ctrl with Enter breaks a line
(`\n` in the value; a `text:p` per line in ods, `wrapText` in xlsx).

Typing on a selected cell opens the editor over what it held. An input method
composes only in a field that has the focus, so while editing is on an unseen
`textarea` (`odr-sheet-waiting`) lies on the selected cell with the focus, and
becomes the editor once a composition starts. Its keys stay the sheet's.
There is none on a locked cell, none where the host keeps the navigation keys,
and none under a coarse pointer, where a tap opens the editor and a focus could
raise the keyboard. It takes no focus from a field of the host. A composition
cancelled at the start closes the editor without an edit.

A sheet cut by `spreadsheet_limit` states its whole extent in `data-odr-cut`;
enabling the mode, or moving past the rendered extent, refuses with
`sheetCut`.

**Why:** a `td` holds wrappers and shapes, so a static `contenteditable` is the
wrong tool. Refusal is an event, not a silent no-op (decision 7).

### 4. The type follows the content

A strict grammar decides: sign, digits, one decimal separator and an exponent
is a number; anything else is a string. A leading `'` forces a string. Dates
read in the document locale's order and ISO 8601.

A leading `=` is a formula where the page carries the page module. It is
typed as Excel spells it, with `;` between arguments where `,` is the
decimal sign, and function names may be typed as LibreOffice shows them in the
document's language (`SUMME`). The module turns it into the file's syntax
(`of:=SUM([.A1];[.B1])` for ods). Refusals: `formulaInvalid` (does not parse),
`formulaInput` (no module), `outOfScope` (the `paragraph` scope, so a host
can hold formulas back as policy).

The decimal separator is the one of `Document::locale`, carried as
`data-odr-locale`; the editor asks `Intl.NumberFormat`, so no locale table
ships. An `.xlsx` states no document locale and uses `.`. The op states the
number with `.` and the text as typed.

**Why:** the file states the type per cell and changes it freely, so a cell
has no fixed type.

### 5. One evaluator, in C++, which the page runs as wasm

The C++ evaluator computes every result. A save recomputes in process. The
page computes the cells an edit reaches with the same evaluator, built as the
page module `odr-page.js` (`wasm/page`), reading the cells off the page, so
a page with no host computes too.

- **Why not JavaScript generated from the tree:** two function libraries that
  drift. **Why not the host:** it would need a decoded document matching the
  page, and a fresh decode per undo. **Why not all of core as wasm:** the page
  would need the file, and the module would be ~4.6 MB instead of ~0.5 MB.
- The module must match the core that renders the page. A release builds it
  once (`page.yml`) and every package embeds that build; a build names it
  with `ODR_PAGE_MODULE`. A build without it locks formula cells and marks
  their results stale.
- The module takes the cells to compute at once. Their order, the cycles a
  document iterates and the ranges of array formulas are the `Recalculator`'s
  (`internal/formula`), which a save runs too. It nests evaluations only so
  deep, as a long chain would overflow the wasm stack. A cell without an
  answer, or one reading what the page does not hold, stays stale and is
  reported through `odr.onCellsStale`.
- The page computes a sheet from that sheet alone. A formula reading a cell
  that an edit reached on another sheet is stale until the save computes it.
- A boolean result takes the words the page's boolean cells show, else the
  document language's (`number_format::boolean_words`).
- The page's log carries the formulas, and a row or column op moves them as
  the writers do, so a cell opens on its moved formula.

**The evaluator has no exceptions.** An app runs the module in whatever
WebView the device has. Native wasm exceptions need Chrome 95; a WebView
before it refuses the whole module. JavaScript-emulated exceptions load
anywhere but make the module larger and evaluation several times slower. So
the evaluator returns its early stops as values (`Result<T>` =
`std::expected<T, Stop>`: no answer, or an error that becomes the function's
result), propagated explicitly at each call site, with no macro. Every formula
function and `CellSource` is `noexcept`; no throwing standard-library call
is used there. The formula code builds as `odr_formula_oz` with
`-fno-exceptions`, so a `throw` there fails the wasm build; the rest the
module links builds with `-fignore-exceptions` (profile
`emscripten-wasm-no-eh`), and `scripts/wasm_has_no_native_eh.py` checks the
result. The rest of core still throws, and the npm package keeps native wasm
exceptions.

### 6. The page stays up until the user saves

The host takes the log from `odr.editing.getOperations()`, never
re-translates for a save, and calls `odr.editing.committed()` after a
successful save. Every op carries its sheet, so logs of separate sheet views
concatenate. An open editor counts: `getOperations()` states its edit without
closing it or touching the page, and `committed()` (or `takeOperations()`, both
in one call) writes that edit into the
cell. Escape in between drops it.

### 7. Host events are flat `odr.on*` callbacks, and the host owns the wording

`onEditRefused`, `onEditChange`, `onEditModeChange`, `onCellsStale`, each
taking one object so fields can be added.

- `code` is an `odr::ErrorCode`, written into the page. Exceptions sit below
  1000, refusals from 1001; codes are appended, never renumbered.
- `reason` spells the code for a log reader; `message` is English for the
  console. A host maps `code` to its own wording.
- An identical refusal repeated within a couple of seconds is dropped.

**Why not `odr.onError`:** a refusal is expected UX, frequent, and carries a
position. Sharing the code table keeps one lookup for both.

### 8. The sheet script owns the position map, and publishes it as `odr.sheet`

`odr.sheet` maps between `td`s and positions (`cellAt`, `positionOf`),
owns the pin, and reads and shows values and formulas by position.

**Why:** the map is not a walk over `colspan`: sorting moves `<tr>`s, so a row
is named by its `<th>` label, and a `rowspan` leaves positions unwritten. The
script that reorders rows has to own the map. The read-only view does not
carry the editor, so they stay separate scripts. Coordinates are always the
ones an op names, never a DOM index.

A selection holds the rows shown between its ends, so under a sort its rows may
not be neighbours in the file. A delete of them is one op per run of
neighbours, the last run first.

### 9. A style write never edits a shared style

A write copies the style the cell shows; xlsx appends a `font`, `fill` or
`xf` only where no equal one exists. A row or column style also reaches cells
the file does not state yet; an ods row style goes onto the cells, because
LibreOffice applies a row's `table:default-cell-style-name` to every row.

### 10. Everything a file addresses moves with rows and columns

A reference moves with its cell, absolute ones too; one entirely inside
removed cells becomes `#REF!`. Tables, conditional formats, validations,
page breaks, chart ranges, pivot sources, sparklines and ods conditions move
as well. A merged cell grows with an insert inside it and shrinks with a delete.
An edit refuses before writing anything where it would take the start of a
merged cell and not all of it, cut an array formula or a pivot table, push a cell off the grid, remove a table's
header or totals row, or meet a formula that does not parse. A structural op
splits the log, so no op coalesces across it.

### 11. A formula gives the right value or no answer, never a wrong one

ods follows LibreOffice and its `table:calculation-settings`; xlsx follows
Excel's documented rules. Where the two would need an undocumented rule (for
example Excel's comparison tolerance), there is no answer. A corpus test
checks every formula in `test/data/input` against its cached result.

Where the evaluator has no answer, the file stays honest: every xlsx save sets
`calcPr/@fullCalcOnLoad="1"` (ECMA-376 18.2.2) and keeps the old cached
result; ods has no such switch, so an odf write drops the cached result of
every dependent cell, and a cell with a formula and no result renders empty.
`Spreadsheet::recalculate`, and a save or render after an edit, write what
the evaluator computes.

### 12. Every sheet of a workbook is live

A whole-document view holds every sheet in one page.

- Every `.odr-sheet` has a `SheetView` (`spreadsheet/sheet.ts`) and a
  `SheetEditor` (`sheet-editor/sheet.ts`) of its own, with its pin, selection,
  row index, grid, overlay and formula state. What the editors share, the
  history first, is in `sheet-editor/history.ts`.
- `odr.sheet` is the sheet the reader is in (pinned last, or shown under the
  single-page layout); `odr.sheets` lists all. One pin on the page. A sheet's
  editor works on its own sheet's interface (`Sheets.of(table)`), so a
  write cannot land on another sheet because the reader turned the page.
- **One history for every sheet, replayed in order.** A row insert on one
  sheet rewrites `=two!A5` on another; replaying sheet by sheet would move a
  reference typed after the insert too. Undo takes the last step on whichever
  sheet.

### 13. The grid past the content: the renderer states facts, the page draws

`.odr-sheet` carries `data-odr-sheet-extent` (the rendered content),
`data-odr-sheet-max` (the format's last column and row; the file's own
dimensions say nothing about it) and `data-odr-sheet-default-size` (an empty
column's width and row's height, from the file where it states them, else the
application's). No `<td>` is written for an empty cell, so markup, print and a
page without its script are unchanged. `HtmlConfig::spreadsheet_grid` turns
the facts off.

The page draws gridlines as backgrounds and only the ruler labels in view, and
grows the area as the reader scrolls, as Excel's scroll bar does.
`odr.goToCell` jumps there. The area stops below 15 million px, short of
Firefox's element height limit. No grid past a `spreadsheet_limit` cut: that
area holds content the page does not show, and drawing empty cells would claim
it is empty. Screen only, not print.

### 14. Editing past the content makes the rows and columns

An edit there first makes the columns and rows up to the cell, as an insert
would, then edits it like any other; the step owns what it made, so undo
removes them. **Why not a lone cell:** the row index finds a row by its label,
and all chunk tables and the ruler share one set of columns. A budget of
200,000 made cells bounds a far jump; past it the edit refuses with
`unsupportedEdit`. Every engine takes the resulting write (ods with repeated
empty rows, xlsx without `<row>`s, csv).

## Open work

Sheet-level edits are in [structure editing](structure-editing.md#open-work).

- Merge and unmerge cells; column widths and row heights; freeze panes (the
  grid starts past them once they render).
- Inverses for `deleteRows` and `deleteColumns`.
- xlsx: hyperlinks and comments are not modelled; no `cellStyleXfs`
  inheritance; `sheetFormatPr` is not read for the rendered default size.
- The grid stops at the browser's height limit; a spacer could stand in for
  the rows above a far target. An edit past the made-cell budget is refused;
  making only the target row needs the row index to take rows out of order.

Without an answer by choice (decision 11): a dynamic array an edit resizes, a
cell missing from the cached copy of another document, and `INFO`.
