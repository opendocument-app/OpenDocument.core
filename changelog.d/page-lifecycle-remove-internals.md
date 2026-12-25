### Host page API

- `odr.sheet`, `odr.sheets` and `odr.editing` offer what `page-api.d.ts`
  declares. The calls beside it are gone, such as `odr.sheet.valueAt` and
  `formulaAt`. A double click on the cell stands in for `odr.editing.editAt`.
- `odr.sheet.pin(position)` is removed. `odr.goToCell(column, row)` selects a
  cell of the current sheet and scrolls to it. No call stands in for
  `pin(null)`: Escape or a click outside the sheet clears the selection.
- `odr.editing.hasModule()` is removed. `odr.editing.loadFormulas()` tells
  whether the page computes formulas, as a promise and no longer a boolean, and
  loads the module for it. Only an editable spreadsheet has it.
