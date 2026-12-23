### Spreadsheets

- A computed result no longer lands in another cell after its row or column was
  deleted.
- Under a sort, a selection, a copy, a format and a row edit reach the rows as
  shown, not the rows between the two numbers.
- `getOperations()` takes in what an open cell editor holds, and
  `disable()` commits it.
- Delete and Backspace clear the whole selection, a selected row or column too.
- Another participant's edit no longer closes an open cell editor. An undo a
  session cannot be told exactly, as of an overwritten boolean, is refused.
- Enter that ends a composition no longer commits the cell.
- The arrows, Tab and Enter scroll to the cell they reach, and a click in the
  cell editor keeps the selection.
- Every row deleted and undone stands above the empty grid again.
