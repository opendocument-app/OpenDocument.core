### Rendering

- `odr.sheet`, `odr.sheets` and `odr.editing` offer what `page-api.d.ts`
  declares, and no internals beside it. `odr.goToCell` stands in for
  `odr.sheet.pin`, a double click on the cell for `odr.editing.editAt`, and
  `odr.editing.loadFormulas`, a promise, for `odr.editing.hasModule`.
