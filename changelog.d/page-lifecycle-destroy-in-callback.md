### Host page API

- A host can call `destroy()` from inside any callback. What called it threw a
  `TypeError` before.
- `destroy()` calls no callback. It called `onEditModeChange` on a document that
  was being edited.
