### Host page API

- `insertComment`, `insertTable`, `insertImage` and `paste` of `odr.editing`
  go to the last caret where a dialog of the host took the selection away.
  `odr.editing.hasCaret()` tells whether there is one.
