# lifecycle checks

Documents created and destroyed by a host, with `odr.autoStart` off. See
[`page-lifecycle.md`](../../../docs/design/page-lifecycle.md). Run with
`test/browser/lifecycle/serve` (see [`../README.md`](../README.md)).

`leaks.js` runs ahead of the scripts and counts what they start: listeners,
observers, timers and frames. `lifecycle.js` creates a document, uses it,
destroys it, and checks that nothing is left and the markup is as before; then
it does so again on the same root.

- `text.html`: `search.js`, `fonts.js` and `text-scale.js`, and two documents
  side by side.
- `viewport.html`: `viewport.js`, with pages, one page at a time, and chunks.
- `pagination.html`: `document-view.js` and `pagination.js`, with a pass that
  throws.
- `spreadsheet.html`: `spreadsheet.js`, with the pin, the grid and a sort.
- `editing.html`: `editing.js`, with an editor of the check, and a session.
- `sheet-editor.html`: `sheet-editor.js`, with an open cell, edits and two
  locales.
- `document-editor.html`: `document-editor.js`, with typing and a text box.
- `pdf-annotation.html`: `pdf-annotation.js`, with marks, page ops and a stroke
  under way.
- `plaintext.html`: `text.js`, and two documents side by side.
- `read-aloud.html`: `read-aloud.js`, with two documents read at once.
- `presentation.html`: `presentation.js`, with a show that runs on destroy, also
  over the viewport of one page at a time.
- `host-bridge.html`: `host-bridge.js`, which only the document on `<body>` has.
- `create.html`: `odr.create` and `destroy` as a host calls them, with every script
  of a text and with a chunk that loads.
- `two.html`: two texts, two sheets and two presentations side by side: whose a key,
  a copy, a link and a show is.
- `columns.html`: documents in columns that scroll: pages, positions, the fit,
  chunks, the grid and the marks.
- `callbacks.html`: `destroy` inside each callback, at every call of it.
- `home.html`: the document a page creates itself, destroyed and created again.
