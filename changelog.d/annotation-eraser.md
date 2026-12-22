### PDF

- The `"eraser"` tool of `odr.annotation` takes each mark not yet saved that
  it touches, whole. One drag is one undo; `eraserWidth` sets its reach.
- `odr.annotation.undo` takes back a `remove` as well, not only the last
  mark. `onAnnotationChange` says `canUndo`, which a host reads instead of
  `count`: after an erase nothing may be pending and still be undone.
  `clear` drops the history with the marks.
