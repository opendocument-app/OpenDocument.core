### Editing

- A column can be inserted at the right of a table whose file states fewer
  columns than its rows have cells.
- `odr.editing.connect` answers false on a page that cannot be edited.
- Removing or moving several slides calls `onEditChange` once, and its undo
  puts the selection back.

### Pages

- `odr.readAloud.previous()` no longer stops a reading that is still starting.
