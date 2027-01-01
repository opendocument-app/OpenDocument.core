# plain-text editing checks

The editor of the `.txt` view is `plain-text.js`, attached to `odr.editing`. See
[`txt-editing.md`](../../../docs/design/txt-editing.md). Run with
`test/browser/plaintext/serve`; `stream.html` and `presence.html` need
`ODR_PAGE_WASM` (see [`../README.md`](../README.md)).

- `tests.html`: three lines in two chunks, without `contenteditable` (the
  mode puts it on). It also deletes 513 lines across three chunks and checks
  the save log, undo and redo.
- `check-composition.cjs` drives native composition in `fixture.html`: over a
  selection, across a save, and on a connected page.
- `stream.html` and `presence.html` connect the page to a host the checks
  play: its transactions, and the other participants' carets and selections,
  as offsets into the whole text.

Rules the checks follow:

- The log is one `setContent` operation, however long the session runs. There
  are no ids, because there are no elements.
- Each chunk counts on from the lines before it, and a chunk with no line left
  goes.
- Two identical refusals within two seconds are one event (`editing.js`). The
  second read-only check asserts that the edit did not land, not a second
  event.
- The envelope version is asserted. It is the one thing the browser and
  `Document::edit` must agree on.
