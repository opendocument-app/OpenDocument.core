### Editing

- A table whose file states another number of columns than its rows have cells
  refuses new and removed rows and columns with `unsupportedEdit`. The page took
  them, and the save failed.
- `odr.editing.connect` answers false on a page that cannot be edited.
- Removing or moving several slides calls `onEditChange` once, and its undo
  puts the selection back.

### Pages

- `odr.readAloud.previous()` no longer stops a reading that is still starting.
