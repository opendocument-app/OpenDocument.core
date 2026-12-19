# `viewport.js` checks

What the embedded zoom script does is visible only in a browser, so these
checks run by hand and not in `odr_test`.

```bash
test/browser/viewport/serve      # serves on :8731
open http://localhost:8731/tests.html
open http://localhost:8731/chunks.html
open http://localhost:8731/load-all.html
open http://localhost:8731/search.html
open http://localhost:8731/search-early.html
open http://localhost:8731/white-space.html
open http://localhost:8731/search-many.html
open http://localhost:8731/pages.html
open http://localhost:8731/pages-continuous.html
open http://localhost:8731/links.html
open http://localhost:8731/presentation.html
open http://localhost:8731/color-scheme.html
open http://localhost:8731/text-clips.html
```

`serve` serves `viewport.js` out of `src/odr/internal/html/frontend/`, so the
checks run the file the library embeds. `page.html` stands in for a rendered
view. It writes the `:root{--odr-fit;--odr-zoom}` and `body{zoom}` that
`write_zoom_style` writes.

`pages.html` is a view under `HtmlPageLayout::single`: four pages, the rule
`write_page_layout_style` writes, and `#page=2` set before the script runs,
as a host opens the view. It turns pages by `setPage`, the keys, the hash and
`odr.chunks.show`, and removes and inserts pages under the current one.
`pages-continuous.html` is the default layout: every page shows, and
`#page=N` scrolls rather than hides.

Rules the checks follow:

- `?webkit=1` divides an applied zoom back out of chromium's rects, which is
  what webkit returns. So one browser covers the rect space. It does not cover
  the scroll space: `restore()` hands deltas in viewport coordinates to
  `window.scrollBy`, and `rectFactor()` probes only the rect convention. The
  pinch check is worth one run in real safari.
- The pinch focus is 400px down, not at the top. `restore()` runs for 30
  frames, and that loop converges at `y = 1` in any coordinate space.
- `page.html` sets `overflow-anchor: none`, because chromium's own scroll
  anchoring hides script errors. Webkit has none.
- Positions are read as `(scrollY + y) / zoom`, never through the script's
  helpers.

Who fits the width is the one thing a frame cannot check, because `--odr-fit`
`auto` and `view` both measure in one. `tests.html` links the two top-level
pages that can, and each prints its own verdict.

Keep the tab on screen. The browser throttles `requestAnimationFrame` in a
window that is not. The harness dispatches the scroll and resize events
itself, but not the settling frames after them.

Two webkit rules stay uncovered, both about type under an applied `zoom`
(#761): webkit holds the text at its unscaled size unless the zoom is stated
back as `text-size-adjust`, by a factor its cluster heuristics decide, and it
draws no text below 9px. The oracle is a document served to a real webkit.

`chunks.html` checks that `viewport.js` loads a chunk that names its source
once the chunk is near, and one that `odr.chunks.show` shows, as
`HtmlConfig::lazy_loading` writes them (`lazy-loading.md` decision 2).
`chunk-1.js` and `chunk-2.js` are those chunks.

`search.html` checks that `odr.search` counts the hits of the chunks that
have not loaded from the search index, and loads the chunk of a hit when
the reader steps to it (`lazy-loading.md` decision 4). `search-index.js`
is the index, and `search-1.js` and `search-2.js` are the chunks. The
report is text of the page too, so no check names a keyword.
`search-early.html` fills a chunk before the index has counted it.
`search-many.html` loads a chunk with 150,000 hits, beyond the browser's
function argument limit, and checks selection and navigation.

`white-space.html` renames `white-space-collapse` in the stylesheets, so the
fallback for an engine without it is what renders.

`links.html` clicks fragment links in a `srcdoc` frame, which must stay on its
document, and in a page with a URL of its own, which the browser scrolls.

`load-all.html` checks completion before printing, concurrent and in-flight
loads, failures and retries, and the host bridge without turning pages.

`alone.html` checks that a page that shows alone stands in the middle of the
window, through page turns, zooms, another window height and a second page.

## A text clip whose font arrives late

Chromium 91 (the WebView of an Android 12 emulator image) keeps what a
`<clipPath>` of `<text>` drew before its `@font-face` loaded. A current
browser does not, so `text-clips.html` only checks that the clips are touched
once a font has loaded. To see the fault, render a PDF with a `7 Tr` title,
serve it, and open it in Chrome on that emulator several times: without
`redrawTextClips` most loads show the page without its title.

## PDF printing in WKWebView

Issue #1280 needs iOS's `WKWebView.viewPrintFormatter()`, which the browser
pages above do not exercise. Translate a PDF with three A4 pages, serve its
HTML, and load `document.html` in a WKWebView. After navigation and
`await odr.chunks.loadAll()` finish, attach `webView.viewPrintFormatter()` to
a `UIPrintPageRenderer` at page zero. Override both `paperRect` and
`printableRect` with `(0, 0, 595.2756, 841.8898)` points. Draw every page
into a PDF context. Expect three sheets, each containing its original page,
with no alternating blank sheets. Repeat with both `PdfTextMode` values and
with lazy loading enabled.

WebKit's [`PrintContext`](https://github.com/WebKit/WebKit/blob/main/Source/WebCore/page/PrintContext.cpp)
truncates the page height to whole CSS pixels. A4 is
1122.52 pixels tall, so an exact-height content box overflows that print
area and consumes an extra sheet. The PDF renderer rounds the print box
down and scales its contents by the same ratio, including images, selection
text and links. The reduction is less than one CSS pixel; screen dimensions
and the requested paper size stay intact. Integer-height paper such as US
Letter needs no scaling. Shrinking only the box would clip its bottom edge.

Screen page heights keep six significant digits, matching the page widths
and the earlier renderer. More digits can change Firefox's subpixel rounding
and rasterize the SVG differently. The content wrapper fills that screen box;
only print uses the full-precision height before scaling.

`presentation.html` checks `odr.presentation`: a slide copied into an
overlay and fitted to the window, black around it under the dark stylesheet,
keys stepping past a hidden slide, and Escape stopping the show
(`docs/design/presentation-mode.md`).
`presentation.html?old` runs the same without what Chrome before 84 lacks.
