# plain-text editing checks

The editor of the `.txt` view is `text.js`, attached to `odr.editing`. See
[`txt-editing.md`](../../../docs/design/txt-editing.md). The checks run by hand,
like the rest of `test/browser/`.

```bash
test/browser/plaintext/serve     # serves on :8735
open http://localhost:8735/tests.html
ODR_PAGE_WASM=<build>/wasm/page/odr-page.js test/browser/plaintext/serve
open http://localhost:8735/stream.html
open http://localhost:8735/presence.html
```

`serve` serves `text.css`, `editing.js` and `text.js` out of
`src/odr/internal/html/frontend/`, so the checks run the file the library
embeds. `editing.js` goes first, as the library writes it. `error-codes.js` is
built from `src/odr/error_code.{hpp,cpp}` by `test/browser/serve.py`, because
the library writes that table into the page.

`tests.html` is three lines in two chunks, without
`contenteditable`. The mode puts that on. It also deletes 513 lines across
three chunks and checks the save log, undo and redo.

`stream.html` and `presence.html` connect the page to a host the checks play:
its transactions, and the other participants' carets and selections, as
offsets into the whole text.

Rules the checks follow:

- The log is one `setContent` operation, however long the session runs. There
  are no ids, because there are no elements.
- The chunks are checked with the lines. Each chunk counts on from the lines
  before it, and a chunk with no line left goes.
- Two identical refusals within two seconds are one event (`editing.js`). The
  second read-only check asserts that the edit did not land, not a second
  event.
- The envelope version is asserted. It is the one thing the browser and
  `Document::edit` must agree on.
