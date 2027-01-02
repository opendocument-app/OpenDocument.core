# Browser checks

Checks for the scripts the renderer embeds
(`frontend/src/`). What they do is visible only in a browser, so these run on
their own and not in `odr_test`. Each directory has a `README.md` that says what
its pages cover.

```bash
test/browser/<dir>/serve            # prints the URL of every page it serves
node test/browser/run.cjs [dir...]  # runs them headless, as CI does
```

| Directory | Port | Checks |
|---|---|---|
| [`viewport`](viewport/README.md) | 8731 | `viewport.js`: zoom, pages, chunks, search, printing |
| [`sheet`](sheet/README.md) | 8732 | the sheet scripts: overflow, grid, editing, formulas |
| [`annotation`](annotation/README.md) | 8733 | `pdf-editor.js` |
| [`text`](text/README.md) | 8734 | the text editor, collaboration and presence |
| [`pagination`](pagination/README.md) | 8735 | `pagination.js` and editing across pages |
| [`bridge`](bridge/README.md) | 8736 | `host-bridge.js` |
| [`corpus`](corpus/README.md) | 8737 | recorded gestures, replayed through core |
| [`read-aloud`](read-aloud/README.md) | 8738 | `read-aloud.js` |
| [`plaintext`](plaintext/README.md) | 8739 | the `.txt` editor |
| [`lifecycle`](lifecycle/README.md) | 8740 | documents created and destroyed by a host |
| [`fragments`](fragments/README.md) | 8756 | `fragments.js` with a projection |

`page-api.cjs` needs no browser: it holds `page-api.d.ts`, which declares the API
of a page for its host, against the calls and callbacks of `host-bridge.ts`. The
documentation build runs it.

## How the pages run

- `serve.py` serves the check directory. A file name that is not there is
  answered out of `.frontend/`, then out of `test/browser/`. `serve.py` builds
  `frontend/` into `.frontend/` on start as the library does, so a page runs what
  ships. `ODR_FRONTEND_MINIFY=OFF` leaves it readable. `error-codes.js` is built
  from `src/odr/error_code.{hpp,cpp}`, because the library writes that table
  into the page.
- A page loads the scripts in the order the library writes them:
  `editing.js` first. `document-editor.js` is the text editor,
  `sheet-editor.js` the sheet editor.
- Each page prints its own report with a count (`checks.js`), except in
  `pagination`, whose pages say when they are done (`results.js`).
- What pages share is in a few files of plain functions. A page writes its own
  only where it checks something else:

  | File | Holds |
  |---|---|
  | `checks.js` | `check`, `press`, `wait`, `until`, `ops`, `recorded` (what a callback is told) |
  | `text-helpers.js` | `select`, `input`, `texts`, and how another participant shows |
  | `sheet-helpers.js` | `buildSheet`, which writes the sheet of a page, `cell`, `editor`, `write` |
  | `lifecycle/lifecycle.js`, `plaintext/lines.js`, `read-aloud/host.js` | the same for one directory |

  `sheet-helpers.js` goes ahead of the sheet, the others after the scripts under
  check.
- Pages that compute formulas or transform ops load `odr-page.js`, which the
  wasm build writes (`wasm/page`). Pass it to `serve`:
  `ODR_PAGE_WASM=<build-wasm>/wasm/page/odr-page.js test/browser/<dir>/serve`.
  Without it those pages fail their first check.
- Keep the tab on screen. A background window throttles
  `requestAnimationFrame`. Headless Chrome works. A page that loads the wasm
  module compiles it in real time, so drive it over the DevTools protocol, not
  `--virtual-time-budget`.
- `run.cjs` takes a page for done once no `wait` or `until` of `checks.js` is
  pending and no check came for 1.5 s. Race a promise that may never settle
  against `wait`, or the checks after it go missing unseen.
- `run.cjs` and the script-driven checks (`check*.cjs`) use Playwright.
  `PLAYWRIGHT_MODULE` points at `playwright` or `playwright-core` when Node
  cannot find it, `BROWSER=firefox` or `BROWSER=webkit` switches the engine (Chromium is
  the default, CI runs Chromium and WebKit), and `BROWSER_EXECUTABLE` picks a browser binary.
