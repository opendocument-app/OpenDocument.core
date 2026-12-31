### Host page API

- `odr.editing.takeOperations()` answers the edits and starts the page's log
  over, as `getOperations()` and `committed()` do in two calls. What the user
  types in between can no longer get lost.
