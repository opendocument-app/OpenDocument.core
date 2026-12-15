# Spreadsheet editing design

Status: cells edit and save in `.ods`, `.xlsx` and `.csv`, with their
styles, number formats, dates, and inserted and deleted rows and columns.
Formulas parse, track their dependents and evaluate, array formulas,
iterated cycles and references into other documents included. A
recalculation and a save write the results the evaluator computes. An
editable sheet page computes its formula cells as the user edits, and takes
formula input with function names in the language of the document.

Related: [`editing.md`](editing.md) holds the mode frame every editor shares,
[`document-editing.md`](document-editing.md) the document view and
[`txt-editing.md`](txt-editing.md) the plain-text view.
[`odf/AGENTS.md`](../../src/odr/internal/odf/AGENTS.md) and
[`ooxml/spreadsheet/AGENTS.md`](../../src/odr/internal/ooxml/spreadsheet/AGENTS.md)
describe the read side.

## Problem

A sheet adds two format complications over a text document, and one thing
text never had.

- **ODS collapses repeats.** One `<table:table-cell
  table:number-columns-repeated="1000"/>` stands for a thousand cells, a row
  repeats the same way, and an empty cell has no element at all. The cell a
  user types into may not exist as a node.
- **XLSX shares strings.** A `t="s"` cell reads its text from
  `sharedStrings.xml`, so a write into that text edits every cell that shares
  it.
- **Formulas.** A cached result goes stale the moment an input changes.

## Where the code is

| Piece | Where |
|---|---|
| Cell value | `SheetCell::value()` returns a `CellValue`: type, number, text and formula. Abstract hook `sheet_cell_value`; `sheet_cell_value_type` stays the cheap question the renderer asks |
| ODS write | `odf_document.cpp::sheet_set_cell`. `claim_cell` cuts a repeated run and states the `text:p` an empty cell lacks, `grow_to_cell` and `grow_columns` append past the sheet, `reindex_sheet` rebuilds the cell index off the dom |
| ODS save | `odf_document.cpp::save` re-serialises `content.xml` and byte-copies the rest |
| XLSX write | `ooxml_spreadsheet_document.cpp::sheet_set_cell`. `insert_cell` states a `<c>` the file lacks. A string goes inline as `t="inlineStr"`, never back into `sharedStrings.xml` |
| XLSX save | `ooxml_spreadsheet_document.cpp::save` writes the worksheets and `workbook.xml`, copies the rest, and sets `calcPr/@fullCalcOnLoad="1"` |
| Formulas | `internal/formula/` parses OpenFormula and OOXML into one AST, writes it back, and shifts it for an ooxml shared formula |
| Number formats | `internal/number_format/` parses a format code and formats a number with it; `odf/odf_number_format.cpp` turns an ods data style into a format code |
| Evaluation | `formula::evaluate` computes a parsed formula, or gives no answer. `formula_value.hpp` holds the values and the `Settings`, `formula_function.hpp` the functions. `internal::SheetCellSource` reads the cells of a decoded document, and `abstract::Document::formula_settings` states how it computes. `internal::recalculate` (`sheet_recalculation.cpp`) computes the stale cells and writes them with `SheetAdapter::sheet_set_result`; `internal::Document` notes the edits. `test/src/formula_corpus_test.cpp` holds decision 29 |
| Dependencies | `internal::SheetDependencies`, built off the decoded document and again after a row edit. `Spreadsheet::dependents` and `Spreadsheet::unresolved_formulas` expose it |
| Row and column edits | `formula::SheetEdit` and `formula::move_references` move a reference along either axis, `formula::move_addresses` an address list. `odf_sheet_references.cpp` and `ooxml_spreadsheet_references.cpp` walk what each file addresses |
| Stale results | An odf write drops the cached result of every dependent (`drop_stale_results`). An ooxml write keeps them, because every save sets `fullCalcOnLoad`. `Spreadsheet::recalculate`, and a save or a render after an edit, write what the evaluator computes |
| Browser: sheet script | `html/frontend/spreadsheet.js` owns pin, raise, sort and the position map, and publishes `odr.sheet` |
| Browser: the mode | `html/frontend/editing.js` owns `odr.editing`, the refusals, the log and the `odr.on*` callbacks |
| Browser: sheet editor | `html/frontend/sheet-editing.js` attaches the cell overlay and the stale marks to the mode |
| Browser: page module | `wasm/page/odr_page.cpp` binds `formula::evaluate` and the formatter through embind, over a `CellSource` of JavaScript callbacks. `odr-page.js` carries the wasm inside |
| Wire format | `document.cpp::Document::edit` dispatches the op envelope |
| CSV write and save | `csv_document.cpp`: `set_cell` grows the rows, `save` writes UTF-8 with the line end and the `sep=` line the file had |
| Capabilities | `file_type_table.cpp`: `ods`, `xlsx` and `csv` declare `edit` and `save` |
| Tests | `test/src/document_edit_test.cpp`, `test/src/sheet_dependencies_test.cpp`, `test/browser/sheet/` |

## Decisions

### 1. A cell is the unit of editing, addressed by position

The op is `setCell {sheet, column, row, from, value}`, not an element id and
not a path. `from` is the value the cell held, the op's inverse.

**Why:** an empty cell, and a repeated ODS cell, has no element, so an id
cannot name it. A position can, and it is what the file itself uses. Nothing
is renumbered when the only op replaces a cell's whole content, so the
id-stability question of `editing.md` does not arise for a sheet. Ids stay the
answer for text, where an insertion point inside a paragraph has no position.

Coalescing is a map keyed by position: the first write's `from` and the last
write's `value`. The log is idempotent.

### 2. One op-log envelope

```json
{
  "version": 3,
  "ops": [
    {"op": "setCell", "sheet": 0, "column": 1, "row": 2,
     "from": {"type": "empty"},
     "value": {"type": "number", "number": 12.5, "text": "12.5"}},
    {"op": "setCell", "sheet": 0, "column": 1, "row": 3,
     "from": {"type": "empty"},
     "value": {"type": "string", "text": "total"}},
    {"op": "setCell", "sheet": 0, "column": 1, "row": 4,
     "from": {"type": "string", "text": "old"},
     "value": {"type": "empty"}}
  ]
}
```

`Document::edit` applies an envelope whole or not at all. A style op carries
`from` the same way, with the keys of its `style`. Its `color` is what the cell
states, null for automatic, not what a fill or dark mode shows. `deleteRows` and
`deleteColumns` have no inverse yet: an envelope that fails after one leaves
the document changed, and says so. `version` is the wire version. A document stamp (`editing.md`
decision 7) is not needed for a sheet: a position is meaningful against any
decode of the same file.

### 3. Editing is a browser mode, not markup

`odr.editing.enable()` and `disable()` switch the mode without a second
translate. The page carries only what the browser cannot work out itself:
`data-odr-lock` on a cell that refuses a write, with its reason (`formula`
where the build has no page module, `rich` for a link or anything else
past text and line breaks, `shapes` where the cell is nothing but its anchored
drawings, `array` for every cell of an array formula's range, as Excel edits
no part of one), and `data-odr-editable` on `<body>`. Every other cell is
editable, an empty one included.

The editor is an overlay the script places over the cell, so the sheet's DOM
stays untouched until the commit patches the cell. The overlay is a
`textarea`: Alt or Ctrl with Enter breaks a line, as in Excel and Calc, and
the value states it as `\n`. `.ods` writes a `text:p` per line, and `.xlsx`
keeps the `\n` and turns `wrapText` on, as LibreOffice's export does.

**Why:** a `td` holds wrappers and shapes, so a static `contenteditable` is
the wrong tool. Refusal is an event, not a silent no-op: a click on a locked
cell outlines it and calls `odr.onEditRefused` (decision 7).

A sheet that `spreadsheet_limit` or `spreadsheet_cell_limit` cut states its
whole extent in `data-odr-cut`. Enabling the mode refuses with `sheetCut` and
that extent, and so does a move past the rendered extent, with the position it
aimed at.

The mode itself is generic and lives in `editing.js` (`editing.md` decisions
9 to 12). What stays here is the sheet's own: the overlay, the locks, the
position map and the `setCell` op.

### 4. The type follows the content

A strict grammar parses the typed string: optional sign, digits, one `.`,
optional exponent is a number. Anything else is a string. A leading `'` forces
a string, and the editor opens a string cell with one where the grammar would
read it otherwise.

A leading `=` is a formula, where the page carries the page module (`odr-page.js`). The
user types it as Excel spells it, and with `;` between the arguments and `,`
as the decimal sign where that is the decimal sign of the locale. An array
constant keeps the spelling of an `<f>`, `{1,2;3,4}`, in every locale. The
module turns it into the syntax of the file, and the op states that:
`{"type": "formula", "formula": "of:=SUM([.A1];[.B1])"}`. A formula cell opens
on its formula, spelled the same way. A function name may be typed as
LibreOffice shows it in the language of the document, `SUMME` for `SUM` in a
German one, and a formula cell opens with those names
(`formula::localized_functions`, from LibreOffice's translations by
`tools/formula`). The match ignores the case of ASCII letters only. A formula
that does not parse refuses with `formulaInvalid`. Without the module, a
formula refuses with `formulaInput`. Under the `paragraph` scope it refuses
with `outOfScope`, and the page computes nothing: an edit marks its formulas
stale and raises `odr.onCellsStale`, and the save computes them. So a host
can hold formulas back as policy and tell the user why.

**Why:** the file states the type per cell (`office:value-type`, `c/@t`) and
changes it freely, so a cell has no fixed type. A number cell writes
`office:value` and the `text:p`, or `<v>` alone. A string cell drops
`office:value`, or becomes `t="inlineStr"` with `<is><t>`.

The decimal separator is the one of `Document::locale`, which an `.ods`
states on its default style (`fo:language`, `fo:script`, `fo:country`, or
`style:rfc-language-tag` where those cannot spell it). An
editable sheet page carries it as `data-odr-locale`, and the editor asks
`Intl.NumberFormat` for the separator, so no table of locales ships. The
op states the number with `.` and the text as typed. A point in a German
sheet makes a string, as a comma in an English one does. An `.xlsx` states
no document locale; its editor uses `.`. Number formats control the displayed
value.

### 5. One evaluator, in C++, which the page runs as wasm

The C++ evaluator computes every result. A save recomputes in process. The
page computes the cells an edit reaches with the same evaluator, built as
`odr-page.js` (`wasm/page`). It reads the cells off the page, so a page
with no host computes too.

**Why not JavaScript generated from the tree:** two function libraries that
drift. **Why not the host:** it would need a decoded document that matches
the page, and a fresh decode for each undo. **Why not all of core as wasm:**
the page would need the file, and the module would be 4.6 MB, not 530 KB.

The module is built with `-Oz`, which is about 30% smaller than `-O2` and
about 20% slower: one evaluation takes about 8 µs, which an edit does not
notice. As base64 it adds about 540 KB to a page, so a page carries it
only where it edits an ods or xlsx sheet. Only the emscripten build makes
it, and it must match the core that renders the page. So `release.yml`
builds it first (`page.yml`) and attaches it to the draft as
`odr-page-<tag>.js`. The apple build of the same run embeds it, and the
android, python and conan workflows download it from the release they
publish. A build names it with `ODR_PAGE_MODULE`, as a CMake option or in
the environment, and each release workflow checks that its binary carries it.
That module is built without exception handling, because a WebView before
Chrome 95 cannot compile native wasm exceptions. The evaluator returns its
errors as values ([`formula-without-exceptions.md`](formula-without-exceptions.md)).
A build without it locks the formula cells and marks their results stale.

The page computes in the order the marked cells read each other, so no
evaluation nests in another one: a chain of several hundred cells would
overflow the wasm stack. Where the module has no answer, the cell stays
stale. The page reads only what it shows, so a formula that reads past a
sheet the limits cut, or a sheet that is not in the page, stays stale too.
A boolean result takes the words of the page's boolean cells, because
the file spelled them in the language of whoever saved it: a cell that shows
`FALSCH` makes a true result `WAHR`. A page that shows no boolean takes the
words of the document's language. `number_format::boolean_words` chooses
them, and the module exports it. The log carries the formulas: a row or
column op moves each one as the writers move it (`move` in the module), and
a `setCell` of a formula replaces the one at its position. So the page
computes after a row or column edit, and a cell opens on its moved formula.

Where the evaluator has no answer, the file still has to stay honest.
`.xlsx` has a switch for this, `calcPr/@fullCalcOnLoad="1"` (ECMA-376
18.2.2), set on every save. `.ods` has none, so an odf write removes the
cached result of every dependent cell: the value attributes and the
`text:p`. `Spreadsheet::recalculate` writes back the results it computes. A
cell stating a formula and no result is one a reader has to compute, and
such a cell renders empty here.

### 6. The page stays up until the user saves

The host takes the log from `odr.editing.getOperations()`, never re-translates
for a save, and calls `odr.editing.committed()` after a successful save so the
log resets. Each sheet view runs its own script, so a host showing sheets as
separate pages collects a log per view. Every op carries its sheet, so
concatenation is the merge.

### 7. Host events are flat `odr.on*` callbacks, and the host owns the wording

```js
// {sheet, column, row, reason, code, message}
odr.onEditRefused = function (event) {};
// {dirty, operations, canUndo, canRedo}
odr.onEditChange = function (event) {};
// {editing, editable, reason, code, message}
odr.onEditModeChange = function (event) {};
// {sheet, cells} - the formula cells an edit left computing an old input
odr.onCellsStale = function (event) {};
```

- The `code` is an `odr::ErrorCode` (`src/odr/error_code.hpp`), written into
  the page by `html/frontend.cpp::write_error_codes`. Exceptions sit below
  1000, refusals from 1001. Codes are appended, never renumbered;
  `error_code_test.cpp` and `wasm/tests/enums.test.mjs` pin them.
- `reason` is the same code spelled for a reader of the log. `message` is
  English and for the console; a host maps `code` to its own wording.
- Every callback takes one object, so a field can be added without breaking a
  host.
- The page drops an identical refusal repeated within a couple of seconds.
- `onEditChange` fires on every commit, undo, redo and `committed()`; `dirty`
  drives a save button and a back-press warning.

Attaching: droid and ios assign the callbacks once the WebView has loaded the
page. A browser host assigns on the iframe's `contentWindow.odr` at its
`load`; a cross-origin sandboxed frame is out of scope.

**Why not `odr.onError`:** a refusal is expected UX, frequent, and carries a
position. Sharing the code table keeps one lookup for both.

### 8. The sheet script owns the position map, and publishes it as `odr.sheet`

```js
odr.sheet.cellAt(column, row); // the `td`, null past the sheet's extent
odr.sheet.positionOf(cell);    // {column, row}, null for a header
odr.sheet.pinned();            // {column, row, cell}, null for none
odr.sheet.pin(position);       // null clears; false where there is no cell
odr.sheet.lower();             // puts back a cell the pin raised
odr.sheet.valueAt(column, row);       // what the page shows, as an op states it
odr.sheet.formulaAt(column, row);     // the expression a formula cell states
odr.sheet.showValue(column, row, v);  // shows it, and reflows the row
odr.sheet.reflow(row);                // the spill geometry, measured again
```

**Why:** the map is not a walk over `colspan`. Sorting moves the `<tr>`s, so a
row is named by its `<th>` label, and a `rowspan` leaves positions unwritten.
The script that reorders rows has to own the map, and one owner of the pin
classes and the raise wrapper avoids an overlay open over a cell the other
script lowers. The read-only view does not carry the editor, so the two stay
separate scripts. The coordinates are the ones an op names, never a DOM index.

## Landed

Each item landed as a stack of PRs; the decision numbers are the ones its
commits name.

- **Cell formatting** (decisions 9–13)
  - `Sheet::set_cell_style`, `set_row_style`, `set_column_style` and their
    ops. A style is a delta: the keys of a run, plus `fill` and `align`.
  - A write copies the style the cell shows and never edits a shared one.
    xlsx appends a `font`, `fill` or `xf` only where no equal one exists.
  - A row or column style also reaches cells the file does not state yet.
    An ods row style goes onto the cells, because LibreOffice applies a
    row's `table:default-cell-style-name` to every row.
  - The page selects a rectangle; a header click selects a row or a column.
- **Number formats** (decisions 14–16)
  - `internal/number_format` parses a format code (MS-XLS 2.4.126) and
    formats a number with it. An ods data style is turned into a format
    code first.
  - An editable render states `data-odr-value`, so the editor opens a
    formatted number on its value.
- **Dates and times** (decisions 17–19)
  - A date is days since 1899-12-30, a time its length in days; an xlsx in
    the 1904 system adds 1462.
  - The editor reads a date in the document locale's order, and ISO 8601.
- **Inserted and deleted rows and columns** (decisions 20–28)
  - Ops `insertRows`, `deleteRows`, `insertColumns`, `deleteColumns`, each
    with a sheet, an index and a count; `formula::SheetEdit` takes either
    axis.
  - A reference moves with its cell, an absolute one too. One entirely
    inside removed cells becomes `#REF!`.
  - Everything a file addresses moves too: xlsx tables, conditional formats
    and validations (including `x14`), page breaks, chart ranges, pivot
    sources and places, sparklines, and the ods conditions.
  - An edit refuses before it writes anything where it would cut a merge,
    an array formula or a pivot table, push a cell off the grid (column
    `XFD`), remove a table's header or totals row, or meet a formula that
    does not parse.
  - A structural op splits the log, so no op merges across it.
- **Formula evaluation** (decisions 29–33)
  - `formula::evaluate` gives a value or no answer, never a wrong one. ods
    follows LibreOffice and its `table:calculation-settings`; xlsx follows
    Excel's documented rules. A corpus test checks every formula in
    `test/data/input` against its cached result.
  - Two numbers are equal where they agree to about 15 significant digits;
    an ods sum adds as `KahanSum`. Where Excel's undocumented tolerance and
    15 digits disagree, an xlsx comparison has no answer. An ods `&` spells
    a boolean as the LibreOffice in `meta:generator` does.
  - 123 functions, plus the document's names. `OFFSET`, `INDIRECT` and the
    clock and random functions recompute on every recalculation.
  - Array formulas, dynamic arrays (in the range the file states), iterated
    cycles where the document allows them (`table:iteration`, `calcPr
    iterate`), and references into other documents through the copy the
    file caches.
  - `Spreadsheet::recalculate` computes each stale cell on demand, and a save
    after an edit recalculates. A cell without an answer has no result in
    an ods and keeps its old one in an xlsx, which keeps `fullCalcOnLoad`.
- **Live formulas in the page** (decision 5)
  - An editable ods or xlsx sheet embeds `odr-page.js` and states what
    it reads: the syntax, the `Settings`, the names, and each cell's format
    code, type, `data-odr-formula` and `data-odr-reads`.
  - A commit, undo or redo computes the formula cells it reaches, in
    dependency order. A cell without an answer is marked `odr-sheet-stale`
    and reported through `odr.onCellsStale`.
  - `setCell` takes a formula; the editor takes `=` input (decision 4).

## Formulas, read side

- One recursive-descent parser reads OpenFormula (`of:=SUM([.A1:.B2])`)
  and OOXML (`SUM(A1:B2)`). A formula that does not parse answers nothing.
- An ooxml shared formula reads the master's expression shifted to the
  member's cell.
- `SheetAdapter::sheet_visit_formulas` visits the cells the file spells, so
  a repeated ods row is one node.
- A formula the dependency graph cannot resolve is in
  `Spreadsheet::unresolved_formulas` and keeps its cached result.

## Streaming

A connected sheet page sends every step as a transaction and applies another
participant's `setCell`, styles and row and column ops through the editor's
own paths, onto the history the formula log reads. Undo stops at them. See
[collaborative editing](collaborative-editing.md) decision 3.

## Open work

Sheet-level edits are in [structure editing](structure-editing.md#open-work).

- Merge and unmerge cells.
- Column widths and row heights.
- Freeze panes.
- xlsx: hyperlinks and comments are not modelled, so they can be neither
  read nor written; `text_set_content` throws.
- xlsx styles: no `cellStyleXfs` inheritance (xlsx `AGENTS.md`, open work 2).

These stay without an answer by choice (decision 29):

- A dynamic array that an edit makes larger or smaller. A spill would also
  need the writers to move the range.
- A cell missing from the cached copy of another document. The page holds
  no copy, so such a formula stays stale there.
- `INFO`, which reports the application and system that compute it.
