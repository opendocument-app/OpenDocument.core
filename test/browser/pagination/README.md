# Pagination checks

`pagination.js` and editing across page edges. This is a real-layout test; a
DOM-only emulator cannot verify pagination. See
[`pagination.md`](../../../docs/design/pagination.md) for the supported subset
and open work. Run with `test/browser/pagination/serve` (see
[`../README.md`](../README.md)).

## Pages

- `tests.html` loads the frontend assets and reports PASS/FAIL in `#results`.
  Automation can wait for `body[data-test-result]` to become `pass` or
  `fail`. A 2,000-paragraph source checks that work stops beyond the
  viewport. Shorter sources cover manual breaks, page dimensions,
  first/continuing headers, footers, oversized content and runtime options. A
  long styled paragraph covers line splitting, Unicode, node identity,
  selection and clipboard mapping, live editing, search and synthetic
  composition. Print events check source restoration, not a browser's PDF.
- `opening.html`: a first pass that throws shows the document at once.
- `single.html`: `HtmlPageLayout::single`. One page shown, pagination two
  pages ahead, a page asked for before it is there, `#page=N` at load, End,
  and the page following the caret and a relayout.
- `text-scale.html`: `odr.setTextScale`. Sizes in pt and unsized text scale,
  shape text does not, later edits follow, and the text read stays put.
- `position.html`: `odr.getPosition()` in one layout, `odr.setPosition` in
  others, through relayouts, scrolling and pages not laid out yet.
- `demo.html`: an interactive example, rendered by core with editing on.
  Generate it first:
  `PYTHONPATH=<build>/python python test/browser/pagination/make-demo.py`.
  It links the frontend scripts rather than embedding them, so a script change
  needs no new render. The generated HTML is ignored by git.

## Script checks

These drive the generated demo with Playwright, with the server running. CI
runs them in `python.yml`, which has the `pyodr` they need.

```bash
node test/browser/pagination/check-editing.cjs /tmp/paginated-edit.json
PYTHONPATH=<build>/python python test/browser/pagination/replay-editing.py /tmp/paginated-edit.json
node test/browser/pagination/check-stream.cjs /tmp/paginated-stream.json
PYTHONPATH=<build>/python python test/browser/pagination/replay-stream.py /tmp/paginated-stream.json
node test/browser/pagination/check-scroll.cjs
node test/browser/pagination/check-composition.cjs
node test/browser/pagination/check-fit.cjs    # needs no server
```

- `check-editing.cjs`: real typing, cursor movement, Backspace, Enter and
  undo/redo, and in Chromium native IME across a page edge. It exports the
  operations and the expected text and formatting; `replay-editing.py`
  replays them into core, saves and reopens `demo-document.fodt`, and
  compares.
- `check-stream.cjs` connects the page (`odr.editing.connect`) to a host
  that acknowledges every transaction; `replay-stream.py` applies them one by
  one through an `HtmlEditSession`, which must hold what the page shows, also
  after a save and a reopen.
- `check-scroll.cjs`: scroll position and caret visibility while typing at a
  page split, including intermediate layouts under a one-block frame budget.
- `check-composition.cjs`: native IME against scope and protected-field
  refusals, undo, formatting, search, printing, disabling editing, a missing
  `compositionend` and noncancelable replacement in a split run.
- `check-fit.cjs`: initial and runtime fitting, actual size, explicit width
  and zoom pins, in Chromium and Firefox.

Safari/WebKit and physical mobile keyboards are not covered.
