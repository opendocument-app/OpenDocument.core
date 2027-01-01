# sheet checks

The sheet scripts (`spreadsheet.js`, `sheet-*.js`, `editing.js`): a cell
too narrow for its text, a position no `td` stands at, the grid, editing and
formulas. Run with `test/browser/sheet/serve`. The formula pages,
`stream.html` and `presence.html` need `ODR_PAGE_WASM` (see
[`../README.md`](../README.md)).

`grid.html` is a sheet of three columns by three rows with a maximum of six
by eight, so the grid past the content (`docs/design/spreadsheet-editing.md`) stops
inside one screen. It checks the labels, the growth, `odr.goToCell`, a click
and an arrow onto an empty cell, an edit there below and beside the content
with its undo and redo, an edit left with Escape, a row inserted past the
content, a double click on the grid, a row inserted, the grid switched off,
and a column inserted and deleted. `grid-cut.html` is a sheet
`spreadsheet_limit` cut at two columns: no grid right of the cut, the rows
below go on, and a column inserted at the cut edge is recorded.

`grid-keys.html` is a sheet of four columns by four rows with a gap: Ctrl
and Cmd with an arrow end a run, cross the gap and reach the edge of the
grid, Ctrl+Home and Ctrl+End, Shift widening the selection, and `format`
and a style chord on an empty cell of the grid, with the undo and redo of
what they make.

`sheets.html` is a workbook's page with two sheets under the single-page
layout (`docs/design/spreadsheet-editing.md`): each bound with its own grid, a
column wash naming its sheet, `setPage` choosing the sheet `odr.sheet`
answers for, writes on both in one log in the order taken, one undo history
across them, a row insert undone while the other sheet is shown, one pin on
the page, and an edit past the content touching only its own sheet.

`sheet-gestures.html` is the same workbook with the template of a new sheet:
sheets inserted, moved and removed, what the log names them by, the undo of
each, and what is refused.

A page holds one `.odr-sheet`, except `sheets.html`, which holds two.
`editing.js` owns `odr.editing`, and the other two scripts use it. The page states the frame on `<body>` with `data-odr-editable` and
`data-odr-keyboard`, where `translate` writes it.

- `tests.html`: raising a cell whose text is cut off. The markup is what
  `translate_sheet` writes, cut down to the shapes the script must tell apart:
  a cell that spills over an empty neighbour, one cut at its edge, one that
  keeps the block a stated row height needs, and one that writes its string
  into the `td`. Raising shows all of a cell without moving anything: the box
  goes out of flow, no row changes height, and a click inside it is for the
  text.
- `chunks.html`: a sheet in three tables, one for each chunk of rows
  (`lazy-loading.md` decision 3). A position answers across the chunks. A
  row goes into the chunk of the row it moves, and a chunk with no row left
  goes. A column goes into every table. A write into a far chunk spills only
  once the chunk is near, and a sort keeps the count of each chunk.
- `nochunks.html`: a sheet with `lazy_layout` off, whose rows are in no
  chunk.
- `positions.html`: `odr.sheet` over a merged sheet. `translate_sheet` writes
  no `td` for a position a span covers, so the fixture has a `colspan`, a
  `rowspan`, and a `rowspan` that reaches past the last cell of the row below.
  It also checks that `odr.editing` finds a lock through the same map.
- `editing.html`: the overlay editor, driven through `odr.editing` as a host
  drives it. The shapes: a string cut where its neighbour shows something, a
  formula cell, a cell of several runs, and one whose single run carries a
  style a write must keep. Then undo, redo, the log a save resets, and the
  marks a commit leaves on the formula cells that read what it wrote.
- `keyboard.html`: a page whose config took both key classes away. The
  arrows, Escape, a printable key and the undo chord belong to the host. The
  commands (`editAt`, `undo`) and the keys of an open editor still work.
- `read-only.html`: a page with no editor. A drag across cells spans a
  range, the click that ends it keeps it, and a click on the pin collapses
  it. The arrows, Tab and the Ctrl jumps move the pin; Shift with an arrow
  widens the range. Copy writes the range tab-separated, a merge once and a
  quote quoted, and leaves text the reader selected to the browser.
- `formatting.html`: a selection and what `odr.editing.format` and `toggle`
  do with it. The rectangle from the pin, a shift click, a shift arrow and a
  header; a fill with the dark colour `html::dark_fill` computes; the text
  keys over a cell that writes its string straight in and one whose run the
  file styled; the ops, one undo step per gesture, and the chords.
- `cut.html`: a sheet the limits cut. Enabling the mode and a move past the
  rendered extent refuse with `sheetCut`; the edge of the sheet itself does not.
- `formula-cut.html`: a sheet cut by its columns alone. Formulas and the
  size of the whole sheet follow rows and columns put in and taken out.
- `csv.html`: a page that states `data-odr-sheet-styles="false"`, as a csv
  does. A format and a toggle refuse with `unsupportedEdit`; a value is
  written.
- `draw.html`: the pen and the eraser on two sheets, their undo and what
  another participant draws.
- `lines.html`: cells of several lines, as two `text:p` and as a `<br>`. The
  overlay holds the lines, Alt or Ctrl with Enter breaks one, and Enter
  commits.
- `locale.html`: a page that states `data-odr-locale="de-DE"`. A typed
  number takes the comma of the locale, and a point makes a string.
- `dates.html`: typed dates and times in `en-US`, and a date cell and a time
  cell that open on their value and write nothing when committed unchanged.
- `rows.html`: inserted and deleted rows. The labels below move, a new row
  is plain, an undo puts a row back with what it held, and writes on either
  side of a row op stay apart in the log. A merge grows and shrinks with an
  edit inside it, and a delete of its first row alone refuses.
  The stale marks follow the formula cells as the rows move them, a save
  takes the moves in, and the chords act on a header selection only.
- `columns.html`: the same for inserted and deleted columns: the headers
  are lettered again, a new column states no width, and a `colspan` grows
  and shrinks as a `rowspan` does.
- `formulas.html`: the live results of the evaluator in the page. An edit
  computes the formula cells that read it, in the format of each cell. A
  date, a boolean and an error take their type, and a formula without an
  answer stays stale, a cycle too. An undo, a redo and a save. After a row
  edit a formula computes as the edit moved it, a formula goes into the new
  row, and a row delete computes `#REF!`.
- `formula-chain.html`: a chain of 600 formulas, whose end the first formula
  reads. The editor computes them in the order they read each other, so no
  evaluation nests in another.
- `formula-structure.html`: row and column edits recalculate position-sensitive
  formulas, including ones with no reads, through undo, redo and commits.
- `formula-sheets.html`: references follow row and column edits on another
  sheet, through undo, redo, commit and editing the moved formula. Internal
  tracking does not enter the wire operations.
- `formula-input.html`: formula input in a German sheet. A formula cell
  opens as the user types it, `;` and `,` read as the locale spells them,
  the op states the syntax of the file, and the result shows at once. A new
  formula in an empty cell, one that does not parse, a value over a formula,
  and the undos of all of them. A formula that reads no cell, an array
  constant, a function name with a dot, a formula that takes the format of
  its cell, a name of the document, which a row edit moves, `OFFSET` and
  `INDIRECT`, and `TODAY` and `RAND`, which every edit computes again.
- `formula-scope.html`: under the `paragraph` scope, a typed formula is
  refused with `outOfScope`, and an input marks its formula stale rather than
  computing it. A wider scope computes at the next edit.
- `formula-arrays.html`: an array formula computes every cell of its range,
  and a formula that reads one of them. The range is locked, a row edit
  through it is refused, also through an array that reads no cell, and one
  above it moves it.
- `formula-iteration.html`: an ods that iterates. A cycle computes until no
  cell changes by the difference, as LibreOffice computes it, and so does
  what reads it. A cycle that does not converge stays stale.
- `formula-no-result.html`: error cells without a text read as empty
- `formula-words.html`: a computed boolean takes the words the page shows
  its booleans in, and the pair of the one word it shows: `WAHR` for a page
  that shows `FALSCH`, also in a French document.

- `open-editor.html`: what an open editor holds, at a save, at the end of the
  mode and after Escape. Delete over a range, every row deleted and undone,
  and an arrow that scrolls.
- `sort-editing.html`: a selection, a copy, Delete, a format and row edits
  under a sort follow the rows as shown, and the ops name the rows of the file.
- `stream-editor.html`: another participant's edits around an open editor,
  undos a session cannot be told, and a computed cell whose row went.
- `composition.html`: the page of `check-composition.cjs`, which composes in a
  cell, on a selected cell and on the empty grid, cancels a composition, and
  checks where the field that waits for one takes the focus (see
  [`../README.md`](../README.md)).
- `sorting.html`: the same questions after the sort control moved every row.
  Nothing is merged, because a merged sheet gets no sort control. A row is
  found by its label, not by its position.
